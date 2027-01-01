// SPDX-License-Identifier: Apache-2.0
// A value as bytes and back, for the messages between two processes. The form is private to this library.
//
// First come eight bytes with a mark and the form's number. Then comes the value. A value is a number of four
// bytes for its kind and what the kind has, and each begins at a multiple of four:
//   bool                          four bytes
//   int64, uint64, double, date   eight bytes
//   uuid                          sixteen bytes
//   string, data                  the length in four bytes, and the bytes. A string's last one is 0
//   array                         the count in four bytes, and the values
//   dictionary                    the count, and for each entry the key as a string has it, and the value
//   shmem                         the length in eight bytes
// A file, memory and a port go beside the bytes, as rights of the message in the order in which they are met.
#include "internal.h"
#include <stdlib.h>
#include <string.h>

enum {
	AS_NULL = 1,
	AS_BOOL,
	AS_INT64,
	AS_UINT64,
	AS_DOUBLE,
	AS_DATE,
	AS_DATA,
	AS_STRING,
	AS_UUID,
	AS_ARRAY,
	AS_DICTIONARY,
	AS_FD,
	AS_SHMEM,
	AS_ENDPOINT,
	AS_MACH_SEND,
	AS_MACH_RECV,
};
static const uint32_t mark[2] = {0x43505847 /* GXPC */, 1};
// Whoever sends more in each other has no good in mind, and the stack has an end.
#define DEEPEST 100

struct bytes {
	char *at;
	size_t length, room;
	bool failed;
	struct carried *rights;
	uint32_t count;
};

static void put(struct bytes *to, const void *bytes, size_t length)
{
	size_t whole = (length + 3) & ~(size_t)3;

	if (to->failed || length > UINT32_MAX) {
		to->failed = true;
		return;
	}
	if (to->room - to->length < whole) {
		size_t room = (to->room + whole) * 2;
		char *more = realloc(to->at, room);
		if (more == NULL) {
			to->failed = true;
			return;
		}
		to->at = more;
		to->room = room;
	}
	if (length != 0) {
		memcpy(to->at + to->length, bytes, length);
	}
	memset(to->at + to->length + length, 0, whole - length);
	to->length += whole;
}

static void put_number(struct bytes *to, size_t number)
{
	uint32_t small = (uint32_t)number;

	to->failed |= small != number;
	put(to, &small, sizeof(small));
}

static void put_bytes(struct bytes *to, const void *bytes, size_t length)
{
	put_number(to, length);
	put(to, bytes, length);
}

static void put_right(struct bytes *to, xpc_object_t object, uint32_t kind, mach_msg_type_name_t how)
{
	struct right *right = (struct right *)object;

	put_number(to, kind);
	if (to->rights == NULL || to->count == MOST_CARRIED || right->port == MACH_PORT_NULL) {
		to->failed = true;
		return;
	}
	to->rights[to->count++] = (struct carried){right->port, how};
}

static void put_value(struct bytes *to, xpc_object_t object, int deep)
{
	xpc_type_t type = xpc_get_type(object);

	if (deep > DEEPEST) {
		to->failed = true;
	} else if (type == XPC_TYPE_NULL) {
		put_number(to, AS_NULL);
	} else if (type == XPC_TYPE_BOOL) {
		put_number(to, AS_BOOL);
		put_number(to, xpc_bool_get_value(object));
	} else if (type == XPC_TYPE_INT64 || type == XPC_TYPE_UINT64 || type == XPC_TYPE_DOUBLE || type == XPC_TYPE_DATE) {
		put_number(to, type == XPC_TYPE_INT64 ? AS_INT64 : type == XPC_TYPE_UINT64 ? AS_UINT64 :
		    type == XPC_TYPE_DOUBLE ? AS_DOUBLE : AS_DATE);
		put(to, &((struct number *)object)->positive, 8);
	} else if (type == XPC_TYPE_DATA) {
		put_number(to, AS_DATA);
		put_bytes(to, xpc_data_get_bytes_ptr(object), xpc_data_get_length(object));
	} else if (type == XPC_TYPE_STRING) {
		put_number(to, AS_STRING);
		put_bytes(to, xpc_string_get_string_ptr(object), xpc_string_get_length(object) + 1);
	} else if (type == XPC_TYPE_UUID) {
		put_number(to, AS_UUID);
		put(to, xpc_uuid_get_bytes(object), sizeof(uuid_t));
	} else if (type == XPC_TYPE_ARRAY) {
		put_number(to, AS_ARRAY);
		put_number(to, xpc_array_get_count(object));
		xpc_array_apply(object, ^bool(size_t index, xpc_object_t value) {
			put_value(to, value, deep + 1);
			return !to->failed;
		});
	} else if (type == XPC_TYPE_DICTIONARY) {
		put_number(to, AS_DICTIONARY);
		put_number(to, xpc_dictionary_get_count(object));
		xpc_dictionary_apply(object, ^bool(const char *key, xpc_object_t value) {
			put_bytes(to, key, strlen(key) + 1);
			put_value(to, value, deep + 1);
			return !to->failed;
		});
	} else if (type == XPC_TYPE_FD) {
		put_right(to, object, AS_FD, MACH_MSG_TYPE_COPY_SEND);
	} else if (type == XPC_TYPE_SHMEM) {
		uint64_t length = ((struct right *)object)->length;
		put_right(to, object, AS_SHMEM, MACH_MSG_TYPE_COPY_SEND);
		put(to, &length, sizeof(length));
	} else if (type == XPC_TYPE_ENDPOINT) {
		put_right(to, object, AS_ENDPOINT, MACH_MSG_TYPE_COPY_SEND);
	} else if (type == XPC_TYPE_MACH_SEND) {
		put_right(to, object, AS_MACH_SEND, MACH_MSG_TYPE_COPY_SEND);
	} else if (type == XPC_TYPE_MACH_RECV) {
		put_right(to, object, AS_MACH_RECV, MACH_MSG_TYPE_MOVE_RECEIVE);
	} else {
		to->failed = true;
	}
}

void *xpc_make_serialization(xpc_object_t object, size_t *length)
{
	return xpc_to_bytes(object, 0, length, NULL, NULL);
}

void *xpc_to_bytes(xpc_object_t object, size_t before, size_t *length, struct carried *rights, uint32_t *count)
{
	struct bytes to = {.at = malloc(before + 256), .length = before, .room = before + 256, .rights = rights};

	to.failed = to.at == NULL;
	put(&to, mark, sizeof(mark));
	put_value(&to, object, 0);
	if (to.failed) {
		free(to.at);
		*length = 0;
		return NULL;
	}
	*length = to.length - before;
	if (count != NULL) {
		*count = to.count;
	}
	return to.at;
}

// Reading: every length and every count is held against what is left, and nothing is made before that.

struct reader {
	const char *at;
	size_t left;
	struct carried *rights, *end;
};

static const void *take(struct reader *from, size_t length)
{
	size_t whole = (length + 3) & ~(size_t)3;
	const char *at = from->at;

	if (length > from->left || whole > from->left) {
		return NULL;
	}
	from->at += whole;
	from->left -= whole;
	return at;
}

static bool take_number(struct reader *from, uint32_t *number)
{
	const void *at = take(from, 4);

	if (at != NULL) {
		memcpy(number, at, 4);
	}
	return at != NULL;
}

// A string ends where its length says, and nowhere before.
static const char *take_string(struct reader *from)
{
	uint32_t length;

	if (!take_number(from, &length) || length == 0) {
		return NULL;
	}
	const char *text = take(from, length);
	return text != NULL && strnlen(text, length) == length - 1 ? text : NULL;
}

static xpc_object_t take_right(struct reader *from, xpc_type_t type, size_t length)
{
	struct carried *right = from->rights;
	mach_msg_type_name_t how = type == XPC_TYPE_MACH_RECV ? MACH_MSG_TYPE_PORT_RECEIVE : MACH_MSG_TYPE_PORT_SEND;

	if (right == from->end || right->how != how || !MACH_PORT_VALID(right->name)) {
		return NULL;
	}
	struct right *made = xpc_new(type, sizeof(*made));
	made->port = right->name;
	made->length = length;
	right->name = MACH_PORT_NULL;
	from->rights++;
	return (xpc_object_t)made;
}

static xpc_object_t take_value(struct reader *from, int deep)
{
	uint32_t kind, number;
	uint64_t eight;
	const void *at;
	const char *text;
	xpc_object_t made;

	if (deep > DEEPEST || !take_number(from, &kind)) {
		return NULL;
	}
	switch (kind) {
	case AS_NULL:
		return xpc_null_create();
	case AS_BOOL:
		return take_number(from, &number) && number <= 1 ? xpc_bool_create(number) : NULL;
	case AS_INT64:
	case AS_UINT64:
	case AS_DOUBLE:
	case AS_DATE:
		if ((at = take(from, 8)) == NULL) {
			return NULL;
		}
		memcpy(&eight, at, 8);
		if (kind == AS_DOUBLE) {
			double real;
			memcpy(&real, at, 8);
			return xpc_double_create(real);
		}
		return kind == AS_INT64 ? xpc_int64_create(eight) : kind == AS_DATE ? xpc_date_create(eight) :
		    xpc_uint64_create(eight);
	case AS_DATA:
		if (!take_number(from, &number) || (at = take(from, number)) == NULL) {
			return NULL;
		}
		return xpc_data_create(at, number);
	case AS_STRING:
		return (text = take_string(from)) != NULL ? xpc_string_create(text) : NULL;
	case AS_UUID:
		return (at = take(from, sizeof(uuid_t))) != NULL ? xpc_uuid_create(at) : NULL;
	case AS_ARRAY:
	case AS_DICTIONARY:
		if (!take_number(from, &number)) {
			return NULL;
		}
		made = kind == AS_ARRAY ? xpc_array_create_empty() : xpc_dictionary_create_empty();
		for (; number > 0; number--) {
			text = kind == AS_DICTIONARY ? take_string(from) : "";
			xpc_object_t value = text != NULL ? take_value(from, deep + 1) : NULL;
			// One key two times would be read one way here and another way there.
			bool good = value != NULL && (kind == AS_ARRAY || xpc_dictionary_get_value(made, text) == NULL);
			if (good && kind == AS_ARRAY) {
				xpc_array_append_value(made, value);
			} else if (good) {
				xpc_dictionary_set_value(made, text, value);
			}
			if (value != NULL) {
				xpc_release(value);
			}
			if (!good) {
				xpc_release(made);
				return NULL;
			}
		}
		return made;
	case AS_FD:
		return take_right(from, XPC_TYPE_FD, 0);
	case AS_SHMEM:
		if ((at = take(from, 8)) == NULL) {
			return NULL;
		}
		memcpy(&eight, at, 8);
		return take_right(from, XPC_TYPE_SHMEM, eight);
	case AS_ENDPOINT:
		return take_right(from, XPC_TYPE_ENDPOINT, 0);
	case AS_MACH_SEND:
		return take_right(from, XPC_TYPE_MACH_SEND, 0);
	case AS_MACH_RECV:
		return take_right(from, XPC_TYPE_MACH_RECV, 0);
	default:
		return NULL;
	}
}

xpc_object_t xpc_create_from_serialization(const void *bytes, size_t length)
{
	return xpc_from_bytes(bytes, length, NULL, 0);
}

xpc_object_t xpc_from_bytes(const void *bytes, size_t length, struct carried *rights, uint32_t count)
{
	struct reader from = {bytes, length, rights, rights + count};
	const void *first = take(&from, sizeof(mark));

	if (first == NULL || memcmp(first, mark, sizeof(mark)) != 0) {
		return NULL;
	}
	xpc_object_t made = take_value(&from, 0);
	if (made != NULL && from.left != 0) {
		xpc_release(made);
		return NULL;
	}
	return made;
}
