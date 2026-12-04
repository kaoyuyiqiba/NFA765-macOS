#pragma once
#include <stdint.h>
using thread_call_param_t = void *;
using thread_call_func_t = void (*)(void *, void *);
struct thread_call;
using thread_call_t = thread_call *;
