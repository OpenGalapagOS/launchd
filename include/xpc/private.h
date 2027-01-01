/* SPDX-License-Identifier: Apache-2.0 */
/* What only the system itself calls. */
#ifndef __XPC_PRIVATE_H__
#define __XPC_PRIVATE_H__

#include <xpc/xpc.h>

__BEGIN_DECLS
XPC_ASSUME_NONNULL_BEGIN

XPC_EXPORT bool _xpc_runtime_is_app_sandboxed(void);

/* A value as bytes, which the caller frees. NULL for a value with something of the kernel's in it, like a
 * file, which goes beside the bytes of a message. */
XPC_EXPORT void *_Nullable xpc_make_serialization(xpc_object_t object, size_t *length);
/* NULL for bytes that no value was written as. The bytes may come from anybody. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_create_from_serialization(const void *bytes, size_t length);
/* A property list, in XML or in the binary form. NULL for anything else. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_create_from_plist(const void *bytes, size_t length);
/* A value as a property list in the binary form, which the caller frees. NULL for one with something in it that a
 * property list cannot have. */
XPC_EXPORT void *_Nullable xpc_create_plist(xpc_object_t value, size_t *length);
/* The string is freed with the value. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_string_create_no_copy(const char *string);

/* The right to send to a port, of which the value has one of its own, and the right to receive from one, which the
 * value takes over and which leaves it with the message. */
XPC_EXPORT const struct _xpc_type_s _xpc_type_mach_send;
#define XPC_TYPE_MACH_SEND (&_xpc_type_mach_send)
XPC_EXPORT const struct _xpc_type_s _xpc_type_mach_recv;
#define XPC_TYPE_MACH_RECV (&_xpc_type_mach_recv)
XPC_EXPORT void xpc_dictionary_set_mach_send(xpc_object_t dictionary, const char *key, mach_port_t port);
XPC_EXPORT mach_port_t xpc_dictionary_copy_mach_send(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_mach_recv(xpc_object_t dictionary, const char *key, mach_port_t port);
XPC_EXPORT mach_port_t xpc_dictionary_extract_mach_recv(xpc_object_t dictionary, const char *key);

/* Who sent a message, and who is at the other end, as the kernel says it. */
XPC_EXPORT void xpc_dictionary_get_audit_token(xpc_object_t dictionary, audit_token_t *token);
XPC_EXPORT void xpc_connection_get_audit_token(xpc_connection_t connection, audit_token_t *token);
XPC_EXPORT bool xpc_dictionary_expects_reply(xpc_object_t dictionary);

/* Messages without a connection, as launchd and those who ask it have them. The errors are those of mach_msg. */
XPC_EXPORT kern_return_t xpc_port_ask(mach_port_t server, xpc_object_t message,
    xpc_object_t _Nullable *_Nonnull answer);
/* Waits for the next one. KERN_INVALID_VALUE for one that has no dictionary. If that is because the kernel gives back
 * a port that its receiver let go of (MACH_NOTIFY_PORT_DESTROYED), the right to receive is in *returned. */
XPC_EXPORT kern_return_t xpc_port_receive(mach_port_t port, xpc_object_t _Nullable *_Nonnull message,
    mach_port_t *_Nullable returned);
/* Sends what xpc_dictionary_create_reply made. */
XPC_EXPORT kern_return_t xpc_port_answer(xpc_object_t answer);

/* What the signature of a program says that it may do. Nothing here has such a signature, so that there is none. NULL
 * asks for this program. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_copy_entitlement_for_token(const char *name,
    audit_token_t *_Nullable token);

/* A service that starts others when something happens (LaunchEvents). The handler gets who wants to know of what, and
 * first that there are no more of those who asked before it began. launchd keeps no such list yet, so that nobody
 * ever asks. */
typedef struct xpc_event_publisher_s *xpc_event_publisher_t;
typedef enum {
	XPC_EVENT_PUBLISHER_ACTION_ADD,
	XPC_EVENT_PUBLISHER_ACTION_REMOVE,
	XPC_EVENT_PUBLISHER_ACTION_INITIAL_BARRIER,
} xpc_event_publisher_action_t;
typedef void (^xpc_event_publisher_handler_t)(xpc_event_publisher_action_t action, uint64_t token,
    xpc_object_t _Nullable descriptor);
typedef void (^xpc_event_publisher_error_handler_t)(int error);
XPC_EXPORT xpc_event_publisher_t xpc_event_publisher_create(const char *stream, dispatch_queue_t queue);
XPC_EXPORT void xpc_event_publisher_set_handler(xpc_event_publisher_t publisher,
    xpc_event_publisher_handler_t handler);
XPC_EXPORT void xpc_event_publisher_set_error_handler(xpc_event_publisher_t publisher,
    xpc_event_publisher_error_handler_t handler);
XPC_EXPORT void xpc_event_publisher_set_throttling(xpc_event_publisher_t publisher, uint64_t most);
XPC_EXPORT void xpc_event_publisher_activate(xpc_event_publisher_t publisher);
/* An error of errno.h: ESRCH for somebody who did not ask. */
XPC_EXPORT int xpc_event_publisher_fire_noboost(xpc_event_publisher_t publisher, uint64_t token, xpc_object_t payload);
XPC_EXPORT au_asid_t xpc_event_publisher_get_subscriber_asid(xpc_event_publisher_t publisher, uint64_t token);
typedef char event_name_t[128];
/* The label of the service that a token is of. Whether there is one. */
XPC_EXPORT bool xpc_get_service_identifier_for_token(uint64_t token, event_name_t label);

XPC_ASSUME_NONNULL_END
__END_DECLS

#endif /* __XPC_PRIVATE_H__ */
