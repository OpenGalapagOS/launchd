// SPDX-License-Identifier: Apache-2.0
// The values that hold no others.
#include "internal.h"
#include <mach/mach_vm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fileport.h>
#include <sys/reason.h>
#include <time.h>

#define ALWAYS .references = _OS_OBJECT_GLOBAL_REFCNT, .outside_references = _OS_OBJECT_GLOBAL_REFCNT

struct _xpc_bool_s {
	struct number number;
};
const struct _xpc_bool_s _xpc_bool_true = {{{.isa = &_xpc_type_bool, ALWAYS}, .yes = true}};
const struct _xpc_bool_s _xpc_bool_false = {{{.isa = &_xpc_type_bool, ALWAYS}, .yes = false}};
static const struct value nothing = {.isa = &_xpc_type_null, ALWAYS};

// The errors are dictionaries with one entry, their text, and of a kind of their own.
const char *const _xpc_error_key_description = "XPCErrorDescription";
#define ERROR(name, words) \
	static const struct string name##_text = {{.isa = &_xpc_type_string, ALWAYS}, words, sizeof(words) - 1}; \
	static struct entry name##_entry = {"XPCErrorDescription", (xpc_object_t)&name##_text}; \
	const struct _xpc_dictionary_s name = {{.isa = &_xpc_type_error, ALWAYS}, 1, 1, &name##_entry}
ERROR(_xpc_error_connection_interrupted, "Connection interrupted");
ERROR(_xpc_error_connection_invalid, "Connection invalid");
ERROR(_xpc_error_termination_imminent, "Process termination imminent");
ERROR(_xpc_error_peer_code_signing_requirement, "Peer forbidden by its code signing requirement");

void xpc_misused(const char *form, ...)
{
	char text[256];
	va_list arguments;

	va_start(arguments, form);
	vsnprintf(text, sizeof(text), form, arguments);
	va_end(arguments);
	abort_with_reason(OS_REASON_LIBXPC, 1, text, 0);
}

xpc_object_t xpc_null_create(void) { return (xpc_object_t)&nothing; }

xpc_object_t xpc_bool_create(bool value) { return value ? XPC_BOOL_TRUE : XPC_BOOL_FALSE; }

#define NUMBER(kind, KIND, type, field) \
	xpc_object_t xpc_##kind##_create(type value) \
	{ \
		struct number *made = xpc_new(XPC_TYPE_##KIND, sizeof(*made)); \
		made->field = value; \
		return (xpc_object_t)made; \
	}
NUMBER(int64, INT64, int64_t, whole)
NUMBER(uint64, UINT64, uint64_t, positive)
NUMBER(double, DOUBLE, double, real)
NUMBER(date, DATE, int64_t, whole)

// A value of another kind is as one that is 0.
#define VALUE(kind, KIND, type, field) \
	type xpc_##kind##_get_value(xpc_object_t object) \
	{ \
		return xpc_is(object, XPC_TYPE_##KIND) ? ((struct number *)object)->field : 0; \
	}
VALUE(bool, BOOL, bool, yes)
VALUE(int64, INT64, int64_t, whole)
VALUE(uint64, UINT64, uint64_t, positive)
VALUE(double, DOUBLE, double, real)
VALUE(date, DATE, int64_t, whole)

xpc_object_t xpc_date_create_from_current(void) { return xpc_date_create(clock_gettime_nsec_np(CLOCK_REALTIME)); }

static void *kept(const void *bytes, size_t length)
{
	void *copy = malloc(length ? length : 1);

	if (copy == NULL) {
		xpc_misused("no memory for a value of %zu bytes", length);
	}
	if (length != 0) {
		memcpy(copy, bytes, length);
	}
	return copy;
}

xpc_object_t xpc_data_create(const void *bytes, size_t length)
{
	struct data *made = xpc_new(XPC_TYPE_DATA, sizeof(*made));

	made->bytes = kept(bytes, length);
	made->length = length;
	return (xpc_object_t)made;
}

xpc_object_t xpc_data_create_with_dispatch_data(dispatch_data_t data)
{
	struct data *made = xpc_new(XPC_TYPE_DATA, sizeof(*made));

	made->mapped = dispatch_data_create_map(data, &made->bytes, &made->length);
	return (xpc_object_t)made;
}

size_t xpc_data_get_length(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_DATA) ? ((struct data *)object)->length : 0;
}

const void *xpc_data_get_bytes_ptr(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_DATA) ? ((struct data *)object)->bytes : NULL;
}

size_t xpc_data_get_bytes(xpc_object_t object, void *buffer, size_t offset, size_t length)
{
	size_t all = xpc_data_get_length(object);

	if (offset >= all) {
		return 0;
	}
	length = length < all - offset ? length : all - offset;
	memcpy(buffer, (const char *)xpc_data_get_bytes_ptr(object) + offset, length);
	return length;
}

xpc_object_t xpc_string_create_no_copy(const char *string)
{
	struct string *made = xpc_new(XPC_TYPE_STRING, sizeof(*made));

	made->text = string;
	made->length = strlen(string);
	return (xpc_object_t)made;
}

xpc_object_t xpc_string_create(const char *string)
{
	return xpc_string_create_no_copy(kept(string, strlen(string) + 1));
}

xpc_object_t xpc_string_create_with_format_and_arguments(const char *form, va_list arguments)
{
	char *text;

	if (vasprintf(&text, form, arguments) < 0) {
		xpc_misused("no string can be made of the form %s", form);
	}
	return xpc_string_create_no_copy(text);
}

xpc_object_t xpc_string_create_with_format(const char *form, ...)
{
	va_list arguments;

	va_start(arguments, form);
	xpc_object_t made = xpc_string_create_with_format_and_arguments(form, arguments);
	va_end(arguments);
	return made;
}

size_t xpc_string_get_length(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_STRING) ? ((struct string *)object)->length : 0;
}

const char *xpc_string_get_string_ptr(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_STRING) ? ((struct string *)object)->text : NULL;
}

xpc_object_t xpc_uuid_create(const uuid_t uuid)
{
	struct uuid *made = xpc_new(XPC_TYPE_UUID, sizeof(*made));

	memcpy(made->bytes, uuid, sizeof(uuid_t));
	return (xpc_object_t)made;
}

const uint8_t *xpc_uuid_get_bytes(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_UUID) ? ((struct uuid *)object)->bytes : NULL;
}

xpc_object_t xpc_fd_create(int fd)
{
	fileport_t port;

	if (fileport_makeport(fd, &port) != 0) {
		return NULL;
	}
	struct right *made = xpc_new(XPC_TYPE_FD, sizeof(*made));
	made->port = port;
	return (xpc_object_t)made;
}

int xpc_fd_dup(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_FD) ? fileport_makefd(((struct right *)object)->port) : -1;
}

xpc_object_t xpc_shmem_create(void *region, size_t length)
{
	struct right *made = xpc_new(XPC_TYPE_SHMEM, sizeof(*made));
	memory_object_size_t size = length;
	kern_return_t result = mach_make_memory_entry_64(mach_task_self(), &size, (memory_object_offset_t)region,
	    VM_PROT_READ | VM_PROT_WRITE | MAP_MEM_VM_SHARE, &made->port, MACH_PORT_NULL);

	if (result != KERN_SUCCESS || size < length) {
		xpc_misused("the memory at %p cannot be shared (%d)", region, result);
	}
	made->length = length;
	return (xpc_object_t)made;
}

size_t xpc_shmem_map(xpc_object_t object, void **region)
{
	mach_vm_address_t address = 0;

	*region = NULL;
	if (!xpc_is(object, XPC_TYPE_SHMEM)) {
		return 0;
	}
	struct right *memory = (struct right *)object;
	size_t whole = mach_vm_round_page(memory->length);
	if (mach_vm_map(mach_task_self(), &address, whole, 0, VM_FLAGS_ANYWHERE, memory->port, 0, false,
	        VM_PROT_READ | VM_PROT_WRITE, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE) != KERN_SUCCESS) {
		return 0;
	}
	*region = (void *)address;
	return whole;
}
