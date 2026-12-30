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
/* The string is freed with the value. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_string_create_no_copy(const char *string);

XPC_ASSUME_NONNULL_END
__END_DECLS

#endif /* __XPC_PRIVATE_H__ */
