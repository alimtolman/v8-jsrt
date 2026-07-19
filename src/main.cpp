#include "main.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <vector>

// Threading model: each runtime_st is owned by a single thread at a time, so
// no v8::Locker or task mutex is needed. initialize()/dispose() remain
// process-global and guarded.

#include "libplatform/libplatform.h"
#include "v8.h"

using namespace v8;

/* internal structures */

namespace {

struct timeout_task {
    uint32_t id = 0;
    bool repeat = false;
    double interval_ms = 0;
    std::chrono::steady_clock::time_point due;
    Global<Function> callback;
    std::vector<Global<Value>> extra_args;
};

char* dup_cstr(const char* s) {
    if (!s) return nullptr;
    const size_t n = std::strlen(s) + 1;
    char* p = static_cast<char*>(std::malloc(n));
    if (p) std::memcpy(p, s, n);
    return p;
}

}  // namespace

struct runtime_st {
    Isolate::CreateParams create_params;
    Isolate* isolate = nullptr;
    Global<Context> context;
    char* last_error = nullptr;

    // Timer state (single-owner-thread, no locking needed).
    std::vector<std::unique_ptr<timeout_task>> tasks;
    std::unordered_set<uint32_t> cleared_while_running;
    uint32_t next_timer_id = 1;
    bool disposing = false;
};

namespace {

std::once_flag init_once;
std::unique_ptr<Platform> platform_;

// Enters a runtime: isolate, handles, context.
struct runtime_scope {
    Isolate::Scope isolate_scope;
    HandleScope handle_scope;
    Local<Context> context;
    Context::Scope context_scope;

    explicit runtime_scope(runtime_st* rt)
        : isolate_scope(rt->isolate),
          handle_scope(rt->isolate),
          context(rt->context.Get(rt->isolate)),
          context_scope(context) {}
};

const FunctionCallbackInfo<Value>& as_info(js_args* args) {
    return *reinterpret_cast<const FunctionCallbackInfo<Value>*>(args);
}

runtime_st* runtime_of(Isolate* isolate) {
    return static_cast<runtime_st*>(isolate->GetData(0));
}

void set_last_error(runtime_st* rt, const char* message) {
    std::free(rt->last_error);
    rt->last_error = dup_cstr(message);
}

void set_last_error(runtime_st* rt, TryCatch& try_catch, const char* fallback) {
    String::Utf8Value message(rt->isolate, try_catch.Exception());
    set_last_error(rt, message.length() != 0 ? *message : fallback);
}

Local<String> make_key(Isolate* isolate, const char* text) {
    return String::NewFromUtf8(isolate, text, NewStringType::kInternalized).ToLocalChecked();
}

// Walks `count` path segments from the global object, creating plain objects
// for segments that are missing or not objects. Returns the last object.
Local<Object> ensure_object_path(Isolate* isolate, Local<Context> context, const char** name, unsigned int count) {
    Local<Object> current = context->Global();

    for (unsigned int i = 0; i < count; i++) {
        Local<String> key = make_key(isolate, name[i]);
        Local<Value> next;

        if (!current->Get(context, key).ToLocal(&next) || !next->IsObject()) {
            next = Object::New(isolate);
            current->Set(context, key, next).Check();
        }

        current = next.As<Object>();
    }

    return current;
}

// Read-only path walk; fails instead of creating objects.
bool resolve_object_path(Isolate* isolate, Local<Context> context, const char** name, unsigned int count, Local<Object>* out) {
    Local<Object> current = context->Global();

    for (unsigned int i = 0; i < count; i++) {
        Local<Value> next;
        if (!current->Get(context, make_key(isolate, name[i])).ToLocal(&next) || !next->IsObject())
            return false;
        current = next.As<Object>();
    }

    *out = current;
    return true;
}

/* timers: setTimeout / setInterval / clearTimeout / clearInterval */

void timer_set(const FunctionCallbackInfo<Value>& info) {
    Isolate* isolate = info.GetIsolate();
    HandleScope handle_scope(isolate);
    Local<Context> context = isolate->GetCurrentContext();
    runtime_st* rt = runtime_of(isolate);
    const bool repeat = info.Data().As<Boolean>()->Value();

    if (info.Length() < 1 || !info[0]->IsFunction()) {
        isolate->ThrowException(String::NewFromUtf8Literal(isolate, "Usage: setTimeout/setInterval(callback[, delay_ms, ...args])"));
        return;
    }

    double delay = 0;
    if (info.Length() >= 2)
        delay = info[1]->NumberValue(context).FromMaybe(0);
    if (!(delay > 0))  // also catches NaN
        delay = 0;

    // A runtime being torn down accepts no new timers.
    if (rt->disposing) {
        info.GetReturnValue().Set(0u);
        return;
    }

    auto task = std::make_unique<timeout_task>();
    task->repeat = repeat;
    task->interval_ms = delay;
    task->due = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(delay));
    task->callback.Reset(isolate, info[0].As<Function>());
    for (int i = 2; i < info.Length(); i++)
        task->extra_args.emplace_back(isolate, info[i]);

    const uint32_t id = rt->next_timer_id++;
    task->id = id;
    rt->tasks.push_back(std::move(task));

    info.GetReturnValue().Set(id);
}

void timer_clear(const FunctionCallbackInfo<Value>& info) {
    Isolate* isolate = info.GetIsolate();
    HandleScope handle_scope(isolate);
    Local<Context> context = isolate->GetCurrentContext();
    runtime_st* rt = runtime_of(isolate);

    if (info.Length() < 1) return;
    const uint32_t id = info[0]->Uint32Value(context).FromMaybe(0);
    if (id == 0) return;

    auto it = std::find_if(rt->tasks.begin(), rt->tasks.end(),
                           [id](const std::unique_ptr<timeout_task>& t) { return t->id == id; });
    if (it != rt->tasks.end())
        rt->tasks.erase(it);
    else
        rt->cleared_while_running.insert(id);  // interval currently executing
}

void install_timers(runtime_st* rt, Local<Context> context) {
    Isolate* isolate = rt->isolate;
    Local<Object> global = context->Global();

    const struct { const char* name; FunctionCallback fn; bool repeat; } defs[] = {
        {"setTimeout", timer_set, false},
        {"setInterval", timer_set, true},
        {"clearTimeout", timer_clear, false},
        {"clearInterval", timer_clear, false},
    };

    for (const auto& def : defs) {
        Local<FunctionTemplate> tmpl = FunctionTemplate::New(isolate, def.fn, Boolean::New(isolate, def.repeat));
        Local<Function> fn = tmpl->GetFunction(context).ToLocalChecked();
        global->Set(context, make_key(isolate, def.name), fn).Check();
    }
}

// Trampoline giving host callbacks a C-only signature.
void native_function_trampoline(const FunctionCallbackInfo<Value>& info) {
    auto host_fn = reinterpret_cast<js_native_function>(
        info.Data().As<External>()->Value(kExternalPointerTypeTagDefault));
    host_fn(reinterpret_cast<js_args*>(const_cast<FunctionCallbackInfo<Value>*>(&info)));
}

}  // namespace

/* exported functions */

void delete_string(const char* str) {
    std::free(const_cast<char*>(str));
}

void initialize() {
    std::call_once(init_once, [] {
        platform_ = platform::NewDefaultPlatform();
        V8::InitializeICU();  // no-op with embedded ICU data, kept for safety
        V8::InitializePlatform(platform_.get());
        V8::Initialize();
    });
}

void dispose() {
    if (!platform_) return;
    V8::Dispose();
    V8::DisposePlatform();
    platform_.reset();
}

runtime_st* create_runtime() {
    runtime_st* runtime = new runtime_st();

    runtime->create_params.array_buffer_allocator = ArrayBuffer::Allocator::NewDefaultAllocator();
    runtime->isolate = Isolate::New(runtime->create_params);
    {
        Isolate::Scope isolate_scope(runtime->isolate);
        HandleScope handle_scope(runtime->isolate);

        runtime->isolate->SetData(0, runtime);

        Local<Context> context = Context::New(runtime->isolate);
        Context::Scope context_scope(context);
        install_timers(runtime, context);
        runtime->context.Reset(runtime->isolate, context);
    }

    return runtime;
}

void dispose_runtime(runtime_st* runtime) {
    if (!runtime) return;

    {
        Isolate::Scope isolate_scope(runtime->isolate);

        // Cancel every pending setTimeout/setInterval callback WITHOUT
        // invoking it, and release the JS functions and arguments they hold.
        // The disposing flag rejects timers scheduled from destructors or GC
        // callbacks that might still run during teardown.
        runtime->disposing = true;
        runtime->tasks.clear();  // Global handles reset by destructors
        runtime->cleared_while_running.clear();

        runtime->context.Reset();
    }

    runtime->isolate->Dispose();
    delete runtime->create_params.array_buffer_allocator;
    std::free(runtime->last_error);
    delete runtime;
}

void process_timeout_tasks(runtime_st* runtime) {
    runtime_scope scope(runtime);
    Isolate* isolate = runtime->isolate;
    const auto now = std::chrono::steady_clock::now();

    // Snapshot the due tasks; anything (re)scheduled during execution waits
    // for the next pump, which also makes zero-delay intervals loop-safe.
    std::vector<std::unique_ptr<timeout_task>> due;
    {
        auto it = std::partition(runtime->tasks.begin(), runtime->tasks.end(),
                                 [now](const std::unique_ptr<timeout_task>& t) { return t->due > now; });
        for (auto move_it = it; move_it != runtime->tasks.end(); ++move_it)
            due.push_back(std::move(*move_it));
        runtime->tasks.erase(it, runtime->tasks.end());
    }

    std::sort(due.begin(), due.end(),
              [](const std::unique_ptr<timeout_task>& a, const std::unique_ptr<timeout_task>& b) { return a->due < b->due; });

    for (auto& task : due) {
        TryCatch try_catch(isolate);
        Local<Function> callback = task->callback.Get(isolate);

        std::vector<Local<Value>> argv;
        argv.reserve(task->extra_args.size());
        for (auto& arg : task->extra_args)
            argv.push_back(arg.Get(isolate));

        Local<Value> result;
        (void)callback->Call(scope.context, scope.context->Global(), static_cast<int>(argv.size()), argv.data()).ToLocal(&result);

        if (try_catch.HasCaught())
            set_last_error(runtime, try_catch, "Unknown execution error");

        if (task->repeat && runtime->cleared_while_running.erase(task->id) == 0) {
            task->due = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(task->interval_ms));
            runtime->tasks.push_back(std::move(task));
        }
    }
}

unsigned int timeout_tasks_count(runtime_st* runtime) {
    return static_cast<unsigned int>(runtime->tasks.size());
}

int get_args_count(js_args* args) {
    return as_info(args).Length();
}

int32_t get_args_integer_at(js_args* args, const unsigned int index) {
    const FunctionCallbackInfo<Value>& info = as_info(args);
    if (static_cast<int>(index) >= info.Length()) return 0;

    HandleScope handle_scope(info.GetIsolate());
    Local<Context> context = info.GetIsolate()->GetCurrentContext();
    return info[index]->Int32Value(context).FromMaybe(0);
}

void get_args_string_at(js_args* args, const unsigned int index, char** out_value) {
    const FunctionCallbackInfo<Value>& info = as_info(args);
    if (static_cast<int>(index) >= info.Length()) {
        *out_value = nullptr;
        return;
    }

    HandleScope handle_scope(info.GetIsolate());
    String::Utf8Value var_string(info.GetIsolate(), info[index]);
    *out_value = dup_cstr(*var_string);
}

void set_callback_return_boolean(js_args* args, const bool value) {
    as_info(args).GetReturnValue().Set(value);
}

void set_callback_return_bytes(js_args* args, const uint8_t* array, const unsigned int count) {
    const FunctionCallbackInfo<Value>& info = as_info(args);
    Isolate* isolate = info.GetIsolate();
    HandleScope handle_scope(isolate);
    Local<Context> context = isolate->GetCurrentContext();
    Local<Array> js_value = Array::New(isolate, count);

    for (unsigned int i = 0; i < count; ++i)
        js_value->Set(context, i, Integer::New(isolate, array[i])).Check();

    info.GetReturnValue().Set(js_value);
}

void set_callback_return_double(js_args* args, const double value) {
    as_info(args).GetReturnValue().Set(value);
}

void set_callback_return_integer(js_args* args, const int32_t value) {
    as_info(args).GetReturnValue().Set(value);
}

void set_callback_return_string(js_args* args, const char* value) {
    const FunctionCallbackInfo<Value>& info = as_info(args);
    HandleScope handle_scope(info.GetIsolate());
    Local<String> js_value;

    if (String::NewFromUtf8(info.GetIsolate(), value ? value : "").ToLocal(&js_value))
        info.GetReturnValue().Set(js_value);
}

void get_error(runtime_st* runtime, char** out_value) {
    *out_value = dup_cstr(runtime->last_error);
}

void get_variable(runtime_st* runtime, const char* name, char** out_value) {
    runtime_scope scope(runtime);
    TryCatch try_catch(runtime->isolate);

    Local<Value> var_value;
    if (!scope.context->Global()->Get(scope.context, make_key(runtime->isolate, name)).ToLocal(&var_value)) {
        set_last_error(runtime, try_catch, "Unknown execution error");
        *out_value = nullptr;
        return;
    }

    String::Utf8Value var_string(runtime->isolate, var_value);
    *out_value = dup_cstr(*var_string);
}

bool has_property(runtime_st* runtime, const char* obj, const char* prop) {
    runtime_scope scope(runtime);
    TryCatch try_catch(runtime->isolate);

    Local<Value> obj_value;
    if (!scope.context->Global()->Get(scope.context, make_key(runtime->isolate, obj)).ToLocal(&obj_value) || !obj_value->IsObject())
        return false;

    return obj_value.As<Object>()->Has(scope.context, make_key(runtime->isolate, prop)).FromMaybe(false);
}

bool run_script(runtime_st* runtime, const char* js_script, const bool eval, char** out_value) {
    runtime_scope scope(runtime);
    TryCatch try_catch(runtime->isolate);
    Local<String> source;
    Local<Script> script;
    Local<Value> result;

    if (!String::NewFromUtf8(runtime->isolate, js_script).ToLocal(&source)) {
        set_last_error(runtime, "Script too long");
        return false;
    }

    if (!Script::Compile(scope.context, source).ToLocal(&script)) {
        set_last_error(runtime, try_catch, "Unknown compilation error");
        return false;
    }

    if (!script->Run(scope.context).ToLocal(&result)) {
        set_last_error(runtime, try_catch, "Unknown execution error");
        return false;
    }

    if (eval && out_value) {
        String::Utf8Value result_str(runtime->isolate, result);
        *out_value = dup_cstr(*result_str);
    }

    return true;
}

void set_native_function(runtime_st* runtime, const char** name, const unsigned int count, const js_native_function callback) {
    runtime_scope scope(runtime);
    Isolate* isolate = runtime->isolate;

    Local<Object> parent = ensure_object_path(isolate, scope.context, name, count - 1);
    Local<External> data =
        External::New(isolate, reinterpret_cast<void*>(callback), kExternalPointerTypeTagDefault);
    Local<FunctionTemplate> tmpl = FunctionTemplate::New(isolate, native_function_trampoline, data);
    Local<Function> fn = tmpl->GetFunction(scope.context).ToLocalChecked();

    parent->Set(scope.context, make_key(isolate, name[count - 1]), fn).Check();
}

void set_new_array(runtime_st* runtime, const char** name, const unsigned int count) {
    runtime_scope scope(runtime);
    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);

    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), Array::New(runtime->isolate)).Check();
}

void set_new_object(runtime_st* runtime, const char** name, const unsigned int count) {
    runtime_scope scope(runtime);
    ensure_object_path(runtime->isolate, scope.context, name, count);
}

void set_var_boolean(runtime_st* runtime, const char** name, const unsigned int count, const bool value) {
    runtime_scope scope(runtime);
    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);

    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), Boolean::New(runtime->isolate, value)).Check();
}

void set_var_double(runtime_st* runtime, const char** name, const unsigned int count, const double value) {
    runtime_scope scope(runtime);
    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);

    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), Number::New(runtime->isolate, value)).Check();
}

bool set_var_from_eval(runtime_st* runtime, const char** name, const unsigned int count, const char* js_script) {
    runtime_scope scope(runtime);
    TryCatch try_catch(runtime->isolate);
    Local<String> source;
    Local<Script> script;
    Local<Value> js_value;

    if (!String::NewFromUtf8(runtime->isolate, js_script).ToLocal(&source)) {
        set_last_error(runtime, "Script too long");
        return false;
    }

    if (!Script::Compile(scope.context, source).ToLocal(&script)) {
        set_last_error(runtime, try_catch, "Unknown compilation error");
        return false;
    }

    if (!script->Run(scope.context).ToLocal(&js_value)) {
        set_last_error(runtime, try_catch, "Unknown execution error");
        return false;
    }

    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);
    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), js_value).Check();

    return true;
}

bool set_var_from_exist(runtime_st* runtime, const char** name1, const unsigned int count1, const char** name2, const unsigned int count2) {
    runtime_scope scope(runtime);
    Isolate* isolate = runtime->isolate;

    Local<Object> source_parent;
    if (!resolve_object_path(isolate, scope.context, name2, count2 - 1, &source_parent)) {
        set_last_error(runtime, "Source path does not exist");
        return false;
    }

    Local<Value> value;
    if (!source_parent->Get(scope.context, make_key(isolate, name2[count2 - 1])).ToLocal(&value)) {
        set_last_error(runtime, "Source property is not accessible");
        return false;
    }

    Local<Object> target_parent = ensure_object_path(isolate, scope.context, name1, count1 - 1);
    target_parent->Set(scope.context, make_key(isolate, name1[count1 - 1]), value).Check();

    return true;
}

void set_var_integer(runtime_st* runtime, const char** name, const unsigned int count, const int32_t value) {
    runtime_scope scope(runtime);
    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);

    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), Integer::New(runtime->isolate, value)).Check();
}

void set_var_long(runtime_st* runtime, const char** name, const unsigned int count, const int64_t value) {
    runtime_scope scope(runtime);
    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);

    // JS numbers are doubles; values beyond 2^53 lose precision, as before.
    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), Number::New(runtime->isolate, static_cast<double>(value))).Check();
}

void set_var_null(runtime_st* runtime, const char** name, const unsigned int count) {
    runtime_scope scope(runtime);
    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);

    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), Null(runtime->isolate)).Check();
}

void set_var_string(runtime_st* runtime, const char** name, const unsigned int count, const char* value) {
    runtime_scope scope(runtime);
    Local<String> js_value;

    if (!String::NewFromUtf8(runtime->isolate, value ? value : "").ToLocal(&js_value)) {
        set_last_error(runtime, "String too long");
        return;
    }

    Local<Object> parent = ensure_object_path(runtime->isolate, scope.context, name, count - 1);
    parent->Set(scope.context, make_key(runtime->isolate, name[count - 1]), js_value).Check();
}
