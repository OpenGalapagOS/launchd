/* SPDX-License-Identifier: Apache-2.0 */
/* How the values of libxpc are laid out. Every value is an object of libdispatch's class OS_object: its first
 * word is its class, and the two counts after it are libdispatch's. A value's kind is its class. */
#pragma once
#include <os/object_private.h>
#include <xpc/private.h>

struct value {
	_OS_OBJECT_HEADER(const void *isa, references, outside_references);
};
/* bool, int64, uint64, double and date. */
struct number {
	struct value head;
	union {
		bool yes;
		int64_t whole;
		uint64_t positive;
		double real;
	};
};
struct data {
	struct value head;
	const void *bytes;
	size_t length;
	dispatch_data_t mapped; /* What the bytes are of, if they are not the value's own. */
};
struct string {
	struct value head;
	const char *text;
	size_t length;
};
struct uuid {
	struct value head;
	uuid_t bytes;
};
/* fd, shmem, endpoint, mach_send and mach_recv: a right to something of the kernel's. */
struct right {
	struct value head;
	mach_port_t port;
	size_t length;
};
struct array {
	struct value head;
	size_t count, room;
	xpc_object_t *values;
};
struct entry {
	char *key;
	xpc_object_t value;
	size_t hash;
};
/* The entries are in the order they came in. With more than a few, places says where each is: a number is one
 * more than the entry's, and 0 is a free place. */
struct _xpc_dictionary_s {
	struct value head;
	size_t count, room;
	struct entry *entries;
	uint32_t *places;
	size_t places_count;
	struct origin *origin;
};
/* Where a message came from, and where an answer goes. */
struct origin {
	mach_port_t answer_to; /* the right to send once, or 0 */
	bool is_answer;
	xpc_connection_t remote;
	audit_token_t sender;
};
/* A right of a message, and what the kernel does with it. */
struct carried {
	mach_port_t name;
	mach_msg_type_name_t how;
};
#define MOST_CARRIED 64

#pragma GCC visibility push(hidden)
/* Room for an object of a class. The class is one of those of classes.m. */
void *xpc_new(xpc_type_t type, size_t size);
/* In a new process: the ports of the old one are not its own. */
void xpc_log_forget(void);
/* Ends the program: it uses a function in a way that cannot be right. */
void xpc_misused(const char *form, ...) __attribute__((__noreturn__, __format__(printf, 1, 2)));
size_t xpc_hash_bytes(const void *bytes, size_t length);
/* What a value has beside its own memory goes with it. */
void xpc_empty(xpc_object_t object);
void xpc_forget_origin(struct origin *origin);
/* Lets go of what a connection has. */
void xpc_end_connection(xpc_object_t connection);
/* A value as bytes, and the rights that go beside them. The bytes come after `before` others, for the caller. */
void *xpc_to_bytes(xpc_object_t object, size_t before, size_t *length, struct carried *rights, uint32_t *count);
/* The other way. Takes over each right that the value has, and leaves 0 in its place. */
xpc_object_t xpc_from_bytes(const void *bytes, size_t length, struct carried *rights, uint32_t count);
/* To be called once, when libobjc has started. */
void xpc_begin_classes(void);
#pragma GCC visibility pop

static inline bool xpc_is(xpc_object_t object, xpc_type_t type)
{
	return object != NULL && xpc_get_type(object) == type;
}
