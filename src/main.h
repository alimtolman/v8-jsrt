#pragma once

/*
 * jsrt - embedded V8 runtime, plain C ABI.
 *
 * This header is intentionally free of V8 and C++ standard library types so
 * it can be consumed by any compiler (MSVC included), regardless of the STL
 * the DLL itself was built with. All pointers returned through char** are
 * owned by the DLL and must be released with delete_string().
 *
 * Threading: each runtime_st belongs to one thread at a time (no concurrent
 * calls into the same runtime). Different runtimes run fully in parallel.
 * dispose_runtime() cancels and destroys all pending setTimeout/setInterval
 * callbacks without invoking them.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

#if defined(_WIN32)
#if defined(JSRT_EXPORTS)
#define JSRT_API __declspec(dllexport)
#else
#define JSRT_API __declspec(dllimport)
#endif
#else
#define JSRT_API __attribute__((visibility("default")))
#endif

/* Opaque handles. */
typedef struct runtime_st runtime_st;
typedef struct js_args js_args; /* callback arguments, valid only inside the callback */

/* Native function callable from JS. Only use js_args with the helpers below. */
typedef void (*js_native_function)(js_args* args);

/* process lifetime */
JSRT_API void initialize(void);
JSRT_API void dispose(void); /* call once, at process shutdown only */

/* runtime lifetime */
JSRT_API runtime_st* create_runtime(void);
JSRT_API void dispose_runtime(runtime_st* runtime);

/* memory */
JSRT_API void delete_string(const char* str);

/* timers: setTimeout/setInterval/clearTimeout/clearInterval are available in
 * JS. Callbacks fire only when the host pumps process_timeout_tasks(); tasks
 * run when their delay has elapsed, intervals reschedule themselves. */
JSRT_API void process_timeout_tasks(runtime_st* runtime);
JSRT_API unsigned int timeout_tasks_count(runtime_st* runtime);

/* callback argument access (only valid during a js_native_function call) */
JSRT_API int get_args_count(js_args* args);
JSRT_API int32_t get_args_integer_at(js_args* args, unsigned int index);
JSRT_API void get_args_string_at(js_args* args, unsigned int index, char** out_value);

/* callback return values (only valid during a js_native_function call) */
JSRT_API void set_callback_return_boolean(js_args* args, bool value);
JSRT_API void set_callback_return_bytes(js_args* args, const uint8_t* array, unsigned int count);
JSRT_API void set_callback_return_double(js_args* args, double value);
JSRT_API void set_callback_return_integer(js_args* args, int32_t value);
JSRT_API void set_callback_return_string(js_args* args, const char* value);

/* runtime operations */
JSRT_API void get_error(runtime_st* runtime, char** out_value); /* nullptr if none */
JSRT_API void get_variable(runtime_st* runtime, const char* name, char** out_value);
JSRT_API bool has_property(runtime_st* runtime, const char* obj, const char* prop);
JSRT_API bool run_script(runtime_st* runtime, const char* js_script, bool eval, char** out_value);

/* variable setters: `name` is a path (e.g. {"app","utils","fn"}, count=3);
 * intermediate objects are created as needed. */
JSRT_API void set_native_function(runtime_st* runtime, const char** name, unsigned int count, js_native_function callback);
JSRT_API void set_new_array(runtime_st* runtime, const char** name, unsigned int count);
JSRT_API void set_new_object(runtime_st* runtime, const char** name, unsigned int count);
JSRT_API void set_var_boolean(runtime_st* runtime, const char** name, unsigned int count, bool value);
JSRT_API void set_var_double(runtime_st* runtime, const char** name, unsigned int count, double value);
JSRT_API bool set_var_from_eval(runtime_st* runtime, const char** name, unsigned int count, const char* js_script);
JSRT_API bool set_var_from_exist(runtime_st* runtime, const char** name1, unsigned int count1, const char** name2, unsigned int count2);
JSRT_API void set_var_integer(runtime_st* runtime, const char** name, unsigned int count, int32_t value);
JSRT_API void set_var_long(runtime_st* runtime, const char** name, unsigned int count, int64_t value);
JSRT_API void set_var_null(runtime_st* runtime, const char** name, unsigned int count);
JSRT_API void set_var_string(runtime_st* runtime, const char** name, unsigned int count, const char* value);

#ifdef __cplusplus
} /* extern "C" */
#endif
