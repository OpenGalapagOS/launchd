/* SPDX-License-Identifier: Apache-2.0 */
/* Connections: a program and a service, or any two that got to know each other, send messages in order and
 * get to know when the other is gone. The names and what a function does are those Apple documents. */
#ifndef __XPC_CONNECTION_H__
#define __XPC_CONNECTION_H__

#ifndef __XPC_H__
#error "Include <xpc/xpc.h> and not this file."
#endif

__BEGIN_DECLS
XPC_ASSUME_NONNULL_BEGIN

#define XPC_CONNECTION_MACH_SERVICE_LISTENER (1 << 0)
#define XPC_CONNECTION_MACH_SERVICE_PRIVILEGED (1 << 1)

typedef void (*xpc_finalizer_t)(void *_Nullable value);

/* A connection does nothing before it is resumed for the first time. Without a name it listens, for those who
 * get an endpoint of it. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t xpc_connection_create(const char *_Nullable name,
    dispatch_queue_t _Nullable target);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t xpc_connection_create_mach_service(const char *name,
    dispatch_queue_t _Nullable target, uint64_t flags);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t xpc_connection_create_from_endpoint(xpc_endpoint_t endpoint);

XPC_EXPORT void xpc_connection_set_target_queue(xpc_connection_t connection, dispatch_queue_t _Nullable target);
/* The handler gets each message, each connection if this one listens, and the errors. */
XPC_EXPORT void xpc_connection_set_event_handler(xpc_connection_t connection, xpc_handler_t handler);
XPC_EXPORT void xpc_connection_activate(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_suspend(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_resume(xpc_connection_t connection);
/* The last that the handler gets is then XPC_ERROR_CONNECTION_INVALID. */
XPC_EXPORT void xpc_connection_cancel(xpc_connection_t connection);

XPC_EXPORT void xpc_connection_send_message(xpc_connection_t connection, xpc_object_t message);
/* When all that was sent before is on its way. */
XPC_EXPORT void xpc_connection_send_barrier(xpc_connection_t connection, dispatch_block_t barrier);
/* The handler gets the answer, or an error, once. */
XPC_EXPORT void xpc_connection_send_message_with_reply(xpc_connection_t connection, xpc_object_t message,
    dispatch_queue_t _Nullable queue, xpc_handler_t handler);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_connection_send_message_with_reply_sync(xpc_connection_t connection,
    xpc_object_t message);

XPC_EXPORT const char *_Nullable xpc_connection_get_name(xpc_connection_t connection);
/* Who is at the other end, as the kernel said it with the last message. */
XPC_EXPORT uid_t xpc_connection_get_euid(xpc_connection_t connection);
XPC_EXPORT gid_t xpc_connection_get_egid(xpc_connection_t connection);
XPC_EXPORT pid_t xpc_connection_get_pid(xpc_connection_t connection);
XPC_EXPORT au_asid_t xpc_connection_get_asid(xpc_connection_t connection);

XPC_EXPORT void xpc_connection_set_context(xpc_connection_t connection, void *_Nullable context);
XPC_EXPORT void *_Nullable xpc_connection_get_context(xpc_connection_t connection);
/* Called with the context when the connection goes. */
XPC_EXPORT void xpc_connection_set_finalizer_f(xpc_connection_t connection, xpc_finalizer_t _Nullable finalizer);

/* A connection as a value, to be given to another process. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_endpoint_t xpc_endpoint_create(xpc_connection_t connection);

/* An answer to a message, to be sent over the connection it came from. NULL if the sender expects none. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_dictionary_create_reply(xpc_object_t original);
XPC_EXPORT xpc_connection_t _Nullable xpc_dictionary_get_remote_connection(xpc_object_t dictionary);
XPC_EXPORT void xpc_dictionary_set_connection(xpc_object_t dictionary, const char *key, xpc_connection_t connection);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t _Nullable xpc_dictionary_create_connection(xpc_object_t dictionary,
    const char *key);
XPC_EXPORT void xpc_array_set_connection(xpc_object_t array, size_t index, xpc_connection_t connection);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t _Nullable xpc_array_create_connection(xpc_object_t array,
    size_t index);

/* A service of an app gives its whole life to this. The handler gets each connection to it. */
typedef void (*xpc_connection_handler_t)(xpc_connection_t connection);
XPC_EXPORT void xpc_main(xpc_connection_handler_t handler) __attribute__((__noreturn__));

XPC_ASSUME_NONNULL_END
__END_DECLS

#endif /* __XPC_CONNECTION_H__ */
