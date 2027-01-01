/* SPDX-License-Identifier: Apache-2.0 */
/* Notifications with something in them, from one program to all others of the user, which the service distnoted passes
 * on. CoreFoundation's distributed center calls this. Every function may be called from any thread. */
#pragma once
#include <xpc/xpc.h>

__BEGIN_DECLS
XPC_ASSUME_NONNULL_BEGIN

/* What came. `object` says who it is about, and `info` what the sender gave. */
typedef void (^xpc_broadcast_handler_t)(const char *name, const char *_Nullable object, xpc_object_t _Nullable info,
    uint64_t flags);
/* Where all that is watched comes to, one after another on a queue of the library. Once, before the first watch. */
XPC_EXPORT void xpc_broadcast_set_handler(xpc_broadcast_handler_t handler);
/* Begins or ends to watch a name, or all names with NULL. What is sent after this has returned is seen. An error of
 * errno.h: EPIPE where there is no service. */
XPC_EXPORT int xpc_broadcast_watch(const char *_Nullable name, bool watches);
/* Goes to those who watch, this program too. `flags` are the caller's, and reach the handler. */
XPC_EXPORT int xpc_broadcast_send(const char *name, const char *_Nullable object, xpc_object_t _Nullable info,
    uint64_t flags);

XPC_ASSUME_NONNULL_END
__END_DECLS
