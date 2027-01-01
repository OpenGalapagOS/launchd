// SPDX-License-Identifier: Apache-2.0
// The classes behind the kinds of values. libxpc/aliases gives each the name xpc.h knows it by.
#include "internal.h"
#include <objc/runtime.h>

@interface OS_xpc_object : OS_OBJECT_CLASS(object)
@end
@implementation OS_xpc_object
- (void)dealloc
{
	xpc_empty((xpc_object_t)self);
	[super dealloc];
}
@end

#define KIND(name) \
	@interface OS_xpc_##name : OS_xpc_object \
	@end \
	@implementation OS_xpc_##name \
	@end
KIND(null)
KIND(bool)
KIND(int64)
KIND(uint64)
KIND(double)
KIND(date)
KIND(data)
KIND(string)
KIND(uuid)
KIND(fd)
KIND(shmem)
KIND(array)
KIND(dictionary)
KIND(error)
KIND(connection)
KIND(endpoint)
KIND(mach_send)
KIND(mach_recv)

void *xpc_new(xpc_type_t type, size_t size) { return (void *)_os_object_alloc_realized(type, size); }

xpc_type_t xpc_get_type(xpc_object_t object) { return (xpc_type_t)((struct value *)object)->isa; }

const char *xpc_type_get_name(xpc_type_t type) { return class_getName((Class)type) + sizeof("OS_xpc_") - 1; }

#undef xpc_retain
#undef xpc_release
xpc_object_t xpc_retain(xpc_object_t object) { return (xpc_object_t)_os_object_retain((_os_object_t)object); }
void xpc_release(xpc_object_t object) { _os_object_release((_os_object_t)object); }

// The first thing of an object's class is to be told that it is used. libdispatch makes objects without that.
void xpc_begin_classes(void)
{
	const xpc_type_t types[] = {XPC_TYPE_NULL, XPC_TYPE_BOOL, XPC_TYPE_INT64, XPC_TYPE_UINT64, XPC_TYPE_DOUBLE,
	    XPC_TYPE_DATE, XPC_TYPE_DATA, XPC_TYPE_STRING, XPC_TYPE_UUID, XPC_TYPE_FD, XPC_TYPE_SHMEM, XPC_TYPE_ARRAY,
	    XPC_TYPE_DICTIONARY, XPC_TYPE_ERROR, XPC_TYPE_CONNECTION, XPC_TYPE_ENDPOINT,
	    XPC_TYPE_MACH_SEND, XPC_TYPE_MACH_RECV};
	for (size_t at = 0; at < sizeof(types) / sizeof(types[0]); at++) {
		[(Class)types[at] class];
	}
}
