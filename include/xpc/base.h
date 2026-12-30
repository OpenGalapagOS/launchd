/* SPDX-License-Identifier: Apache-2.0 */
#ifndef __XPC_BASE_H__
#define __XPC_BASE_H__

#include <Availability.h>
#include <os/object.h>
#include <sys/cdefs.h>

#define XPC_EXPORT extern __attribute__((__visibility__("default")))
#define XPC_RETURNS_RETAINED OS_OBJECT_RETURNS_RETAINED
#define XPC_NOESCAPE __attribute__((__noescape__))
#define XPC_PRINTF(form, first) __attribute__((__format__(printf, form, first)))
#define XPC_GLOBAL_OBJECT(name) ((OS_OBJECT_BRIDGE xpc_object_t)&(name))

#if __has_feature(assume_nonnull)
#define XPC_ASSUME_NONNULL_BEGIN _Pragma("clang assume_nonnull begin")
#define XPC_ASSUME_NONNULL_END _Pragma("clang assume_nonnull end")
#else
#define XPC_ASSUME_NONNULL_BEGIN
#define XPC_ASSUME_NONNULL_END
#endif

#endif /* __XPC_BASE_H__ */
