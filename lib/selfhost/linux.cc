// rivr - register C++ thread-local destructors directly with glibc
// Copyright (C) 2026 René Rebe <rene@exactco.de>
// SPDX-License-Identifier: GPL-2.0-only
extern "C" int __cxa_thread_atexit_impl(void (*)(void*), void*, void*);
extern "C" int __cxa_thread_atexit(void (*dtor)(void*), void* obj, void* handle) {
  return __cxa_thread_atexit_impl(dtor, obj, handle);
}
