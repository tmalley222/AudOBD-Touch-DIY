#pragma once
#include <stddef.h>
#include <stdint.h>
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
using AllocHook=void(*)(size_t,uint32_t,const char *);
inline AllocHook fakeFailure=nullptr;
inline int heap_caps_register_failed_alloc_callback(AllocHook hook){fakeFailure=hook;return 0;}
#if defined(_MSC_VER) && !defined(__clang__)
// The simulated allocator callback and reader run on the same test thread.
#define __atomic_store_n(ptr,value,order) (*(ptr)=(value))
#define __atomic_load_n(ptr,order) (*(ptr))
#endif
