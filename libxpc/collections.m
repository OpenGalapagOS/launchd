// SPDX-License-Identifier: Apache-2.0
// Arrays and dictionaries, and what is done with any value: letting it go, copying, comparing, describing.
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uuid/uuid.h>

// More entries than this are found through a dictionary's places.
#define FEW 8

static void *grown(void *memory, size_t *room, size_t size)
{
	size_t more = *room ? *room * 2 : 4;

	memory = realloc(memory, more * size);
	if (memory == NULL) {
		xpc_misused("no memory for %zu values", more);
	}
	*room = more;
	return memory;
}

static struct array *array_of(xpc_object_t object)
{
	if (!xpc_is(object, XPC_TYPE_ARRAY)) {
		xpc_misused("a function for an array was given another value");
	}
	return (struct array *)object;
}

xpc_object_t xpc_array_create_empty(void) { return (xpc_object_t)xpc_new(XPC_TYPE_ARRAY, sizeof(struct array)); }

xpc_object_t xpc_array_create(const xpc_object_t *objects, size_t count)
{
	xpc_object_t made = xpc_array_create_empty();

	for (size_t at = 0; at < count; at++) {
		xpc_array_append_value(made, objects[at]);
	}
	return made;
}

void xpc_array_append_value(xpc_object_t object, xpc_object_t value)
{
	struct array *array = array_of(object);

	if (value == NULL) {
		xpc_misused("NULL cannot be in an array");
	}
	if (array->count == array->room) {
		array->values = grown(array->values, &array->room, sizeof(xpc_object_t));
	}
	array->values[array->count++] = xpc_retain(value);
}

void xpc_array_set_value(xpc_object_t object, size_t index, xpc_object_t value)
{
	struct array *array = array_of(object);

	if (index == XPC_ARRAY_APPEND) {
		xpc_array_append_value(object, value);
		return;
	}
	if (index >= array->count || value == NULL) {
		xpc_misused("the place %zu of an array of %zu cannot be set to %p", index, array->count, value);
	}
	xpc_object_t before = array->values[index];
	array->values[index] = xpc_retain(value);
	xpc_release(before);
}

size_t xpc_array_get_count(xpc_object_t object) { return xpc_is(object, XPC_TYPE_ARRAY) ? array_of(object)->count : 0; }

xpc_object_t xpc_array_get_value(xpc_object_t object, size_t index)
{
	struct array *array = array_of(object);

	if (index >= array->count) {
		xpc_misused("an array of %zu has no place %zu", array->count, index);
	}
	return array->values[index];
}

bool xpc_array_apply(xpc_object_t object, xpc_array_applier_t applier)
{
	struct array *array = array_of(object);

	for (size_t at = 0; at < array->count; at++) {
		if (!applier(at, array->values[at])) {
			return false;
		}
	}
	return true;
}

// Every error is a dictionary too, which nothing is written into.
static struct _xpc_dictionary_s *dictionary_of(xpc_object_t object, bool writing)
{
	if (!xpc_is(object, XPC_TYPE_DICTIONARY) && (writing || !xpc_is(object, XPC_TYPE_ERROR))) {
		xpc_misused("a function for a dictionary was given another value");
	}
	return (struct _xpc_dictionary_s *)object;
}

size_t xpc_hash_bytes(const void *bytes, size_t length)
{
	size_t hash = 0xcbf29ce484222325; // FNV-1a

	for (size_t at = 0; at < length; at++) {
		hash = (hash ^ ((const unsigned char *)bytes)[at]) * 0x100000001b3;
	}
	return hash;
}

static void place(struct _xpc_dictionary_s *dictionary, size_t entry)
{
	size_t at = dictionary->entries[entry].hash;

	while (dictionary->places[at &= dictionary->places_count - 1] != 0) {
		at++;
	}
	dictionary->places[at] = (uint32_t)entry + 1;
}

static void place_all(struct _xpc_dictionary_s *dictionary)
{
	free(dictionary->places);
	dictionary->places = NULL;
	dictionary->places_count = 0;
	if (dictionary->room <= FEW) {
		return;
	}
	// At most half of the places are taken.
	dictionary->places_count = dictionary->room * 2;
	dictionary->places = calloc(dictionary->places_count, sizeof(uint32_t));
	if (dictionary->places == NULL) {
		xpc_misused("no memory for %zu values", dictionary->room);
	}
	for (size_t at = 0; at < dictionary->count; at++) {
		place(dictionary, at);
	}
}

static struct entry *find(struct _xpc_dictionary_s *dictionary, const char *key, size_t hash)
{
	if (dictionary->places == NULL) {
		for (size_t at = 0; at < dictionary->count; at++) {
			if (!strcmp(dictionary->entries[at].key, key)) {
				return &dictionary->entries[at];
			}
		}
		return NULL;
	}
	for (size_t at = hash;; at++) {
		uint32_t number = dictionary->places[at & (dictionary->places_count - 1)];
		if (number == 0) {
			return NULL;
		}
		struct entry *entry = &dictionary->entries[number - 1];
		if (entry->hash == hash && !strcmp(entry->key, key)) {
			return entry;
		}
	}
}

xpc_object_t xpc_dictionary_create_empty(void)
{
	return (xpc_object_t)xpc_new(XPC_TYPE_DICTIONARY, sizeof(struct _xpc_dictionary_s));
}

xpc_object_t xpc_dictionary_create(const char *const *keys, const xpc_object_t *values, size_t count)
{
	xpc_object_t made = xpc_dictionary_create_empty();

	for (size_t at = 0; at < count; at++) {
		xpc_dictionary_set_value(made, keys[at], values[at]);
	}
	return made;
}

void xpc_dictionary_set_value(xpc_object_t object, const char *key, xpc_object_t value)
{
	struct _xpc_dictionary_s *dictionary = dictionary_of(object, true);

	if (key == NULL) {
		xpc_misused("NULL is no key");
	}
	size_t hash = xpc_hash_bytes(key, strlen(key));
	struct entry *entry = find(dictionary, key, hash);
	if (entry != NULL) {
		xpc_object_t before = entry->value;
		if (value != NULL) {
			entry->value = xpc_retain(value);
		} else {
			size_t at = entry - dictionary->entries;
			free(entry->key);
			memmove(entry, entry + 1, (--dictionary->count - at) * sizeof(*entry));
			place_all(dictionary);
		}
		xpc_release(before);
	} else if (value != NULL) {
		bool more = dictionary->count == dictionary->room;
		if (more) {
			dictionary->entries = grown(dictionary->entries, &dictionary->room, sizeof(*entry));
		}
		char *own = strdup(key);
		if (own == NULL) {
			xpc_misused("no memory for a key");
		}
		dictionary->entries[dictionary->count++] = (struct entry){own, xpc_retain(value), hash};
		if (more) {
			place_all(dictionary);
		} else if (dictionary->places != NULL) {
			place(dictionary, dictionary->count - 1);
		}
	}
}

xpc_object_t xpc_dictionary_get_value(xpc_object_t object, const char *key)
{
	struct entry *entry = find(dictionary_of(object, false), key, xpc_hash_bytes(key, strlen(key)));

	return entry ? entry->value : NULL;
}

size_t xpc_dictionary_get_count(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_DICTIONARY) || xpc_is(object, XPC_TYPE_ERROR) ? dictionary_of(object, false)->count : 0;
}

bool xpc_dictionary_apply(xpc_object_t object, xpc_dictionary_applier_t applier)
{
	struct _xpc_dictionary_s *dictionary = dictionary_of(object, false);

	for (size_t at = 0; at < dictionary->count; at++) {
		if (!applier(dictionary->entries[at].key, dictionary->entries[at].value)) {
			return false;
		}
	}
	return true;
}

// The forms with a type, for both.

static xpc_object_t array_value(xpc_object_t array, size_t index)
{
	return index < xpc_array_get_count(array) ? array_of(array)->values[index] : NULL;
}
#define dictionary_value xpc_dictionary_get_value

#define PUT(what, where, made) \
	do { \
		xpc_object_t value = made; \
		xpc_##what##_set_value(object, where, value); \
		if (value != NULL) { \
			xpc_release(value); \
		} \
	} while (0)
#define SIMPLE(what, place, kind, type) \
	void xpc_##what##_set_##kind(xpc_object_t object, place, type given) { PUT(what, at, xpc_##kind##_create(given)); } \
	type xpc_##what##_get_##kind(xpc_object_t object, place) { return xpc_##kind##_get_value(what##_value(object, at)); }
#define FORMS(what, place) \
	SIMPLE(what, place, bool, bool) \
	SIMPLE(what, place, int64, int64_t) \
	SIMPLE(what, place, uint64, uint64_t) \
	SIMPLE(what, place, double, double) \
	SIMPLE(what, place, date, int64_t) \
	void xpc_##what##_set_data(xpc_object_t object, place, const void *bytes, size_t length) \
	{ \
		PUT(what, at, xpc_data_create(bytes, length)); \
	} \
	const void *xpc_##what##_get_data(xpc_object_t object, place, size_t *length) \
	{ \
		xpc_object_t value = what##_value(object, at); \
		if (length != NULL) { \
			*length = xpc_data_get_length(value); \
		} \
		return xpc_data_get_bytes_ptr(value); \
	} \
	void xpc_##what##_set_string(xpc_object_t object, place, const char *string) \
	{ \
		PUT(what, at, xpc_string_create(string)); \
	} \
	const char *xpc_##what##_get_string(xpc_object_t object, place) \
	{ \
		return xpc_string_get_string_ptr(what##_value(object, at)); \
	} \
	void xpc_##what##_set_uuid(xpc_object_t object, place, const uuid_t uuid) { PUT(what, at, xpc_uuid_create(uuid)); } \
	const uint8_t *xpc_##what##_get_uuid(xpc_object_t object, place) \
	{ \
		return xpc_uuid_get_bytes(what##_value(object, at)); \
	} \
	void xpc_##what##_set_fd(xpc_object_t object, place, int fd) { PUT(what, at, xpc_fd_create(fd)); } \
	int xpc_##what##_dup_fd(xpc_object_t object, place) { return xpc_fd_dup(what##_value(object, at)); } \
	xpc_object_t xpc_##what##_get_array(xpc_object_t object, place) \
	{ \
		xpc_object_t value = what##_value(object, at); \
		return xpc_is(value, XPC_TYPE_ARRAY) ? value : NULL; \
	} \
	xpc_object_t xpc_##what##_get_dictionary(xpc_object_t object, place) \
	{ \
		xpc_object_t value = what##_value(object, at); \
		return xpc_is(value, XPC_TYPE_DICTIONARY) ? value : NULL; \
	}
FORMS(array, size_t at)
FORMS(dictionary, const char *at)

void xpc_empty(xpc_object_t object)
{
	xpc_type_t type = xpc_get_type(object);

	if (type == XPC_TYPE_STRING) {
		free((void *)((struct string *)object)->text);
	} else if (type == XPC_TYPE_DATA) {
		struct data *data = (struct data *)object;
		if (data->mapped != NULL) {
			dispatch_release(data->mapped);
		} else {
			free((void *)data->bytes);
		}
	} else if (type == XPC_TYPE_FD || type == XPC_TYPE_SHMEM || type == XPC_TYPE_ENDPOINT || type == XPC_TYPE_MACH_SEND) {
		mach_port_deallocate(mach_task_self(), ((struct right *)object)->port);
	} else if (type == XPC_TYPE_MACH_RECV) {
		if (((struct right *)object)->port != MACH_PORT_NULL) {
			mach_port_mod_refs(mach_task_self(), ((struct right *)object)->port, MACH_PORT_RIGHT_RECEIVE, -1);
		}
	} else if (type == XPC_TYPE_CONNECTION) {
		xpc_end_connection(object);
	} else if (type == XPC_TYPE_ARRAY) {
		struct array *array = (struct array *)object;
		for (size_t at = 0; at < array->count; at++) {
			xpc_release(array->values[at]);
		}
		free(array->values);
	} else if (type == XPC_TYPE_DICTIONARY) {
		struct _xpc_dictionary_s *dictionary = (struct _xpc_dictionary_s *)object;
		for (size_t at = 0; at < dictionary->count; at++) {
			free(dictionary->entries[at].key);
			xpc_release(dictionary->entries[at].value);
		}
		free(dictionary->entries);
		free(dictionary->places);
		xpc_forget_origin(dictionary->origin);
	}
}

xpc_object_t xpc_copy(xpc_object_t object)
{
	xpc_object_t made;

	if (xpc_is(object, XPC_TYPE_ARRAY)) {
		made = xpc_array_create_empty();
		xpc_array_apply(object, ^bool(size_t index, xpc_object_t value) {
			xpc_object_t copy = xpc_copy(value);
			xpc_array_append_value(made, copy);
			xpc_release(copy);
			return true;
		});
	} else if (xpc_is(object, XPC_TYPE_DICTIONARY)) {
		made = xpc_dictionary_create_empty();
		xpc_dictionary_apply(object, ^bool(const char *key, xpc_object_t value) {
			xpc_object_t copy = xpc_copy(value);
			xpc_dictionary_set_value(made, key, copy);
			xpc_release(copy);
			return true;
		});
	} else {
		// No function changes any other value.
		made = xpc_retain(object);
	}
	return made;
}

bool xpc_equal(xpc_object_t one, xpc_object_t other)
{
	xpc_type_t type = xpc_get_type(one);

	if (one == other) {
		return true;
	}
	if (type != xpc_get_type(other)) {
		return false;
	}
	if (type == XPC_TYPE_BOOL) {
		return xpc_bool_get_value(one) == xpc_bool_get_value(other);
	}
	if (type == XPC_TYPE_DOUBLE) {
		return xpc_double_get_value(one) == xpc_double_get_value(other);
	}
	if (type == XPC_TYPE_INT64 || type == XPC_TYPE_UINT64 || type == XPC_TYPE_DATE) {
		return ((struct number *)one)->positive == ((struct number *)other)->positive;
	}
	if (type == XPC_TYPE_DATA) {
		size_t length = xpc_data_get_length(one);
		return length == xpc_data_get_length(other) &&
		    (length == 0 || !memcmp(xpc_data_get_bytes_ptr(one), xpc_data_get_bytes_ptr(other), length));
	}
	if (type == XPC_TYPE_STRING) {
		return !strcmp(xpc_string_get_string_ptr(one), xpc_string_get_string_ptr(other));
	}
	if (type == XPC_TYPE_UUID) {
		return !uuid_compare(xpc_uuid_get_bytes(one), xpc_uuid_get_bytes(other));
	}
	if (type == XPC_TYPE_FD || type == XPC_TYPE_SHMEM) {
		return ((struct right *)one)->port == ((struct right *)other)->port;
	}
	if (type == XPC_TYPE_ARRAY) {
		return xpc_array_get_count(one) == xpc_array_get_count(other) &&
		    xpc_array_apply(one, ^bool(size_t index, xpc_object_t value) {
			    return xpc_equal(value, xpc_array_get_value(other, index));
		    });
	}
	if (type == XPC_TYPE_DICTIONARY) {
		return xpc_dictionary_get_count(one) == xpc_dictionary_get_count(other) &&
		    xpc_dictionary_apply(one, ^bool(const char *key, xpc_object_t value) {
			    xpc_object_t beside = xpc_dictionary_get_value(other, key);
			    return beside != NULL && xpc_equal(value, beside);
		    });
	}
	return false;
}

size_t xpc_hash(xpc_object_t object)
{
	xpc_type_t type = xpc_get_type(object);
	__block size_t hash = xpc_hash_bytes(xpc_type_get_name(type), strlen(xpc_type_get_name(type)));

	if (type == XPC_TYPE_BOOL) {
		hash += xpc_bool_get_value(object);
	} else if (type == XPC_TYPE_DOUBLE) {
		double value = xpc_double_get_value(object) + 0.0; // The two zeros are equal.
		hash ^= xpc_hash_bytes(&value, sizeof(value));
	} else if (type == XPC_TYPE_INT64 || type == XPC_TYPE_UINT64 || type == XPC_TYPE_DATE) {
		hash ^= xpc_hash_bytes(&((struct number *)object)->positive, sizeof(uint64_t));
	} else if (type == XPC_TYPE_DATA) {
		hash ^= xpc_hash_bytes(xpc_data_get_bytes_ptr(object), xpc_data_get_length(object));
	} else if (type == XPC_TYPE_STRING) {
		hash ^= xpc_hash_bytes(xpc_string_get_string_ptr(object), xpc_string_get_length(object));
	} else if (type == XPC_TYPE_UUID) {
		hash ^= xpc_hash_bytes(xpc_uuid_get_bytes(object), sizeof(uuid_t));
	} else if (type == XPC_TYPE_ARRAY) {
		xpc_array_apply(object, ^bool(size_t index, xpc_object_t value) {
			hash = hash * 31 + xpc_hash(value);
			return true;
		});
	} else if (type == XPC_TYPE_DICTIONARY) {
		// In no order, as two equal ones may have another.
		xpc_dictionary_apply(object, ^bool(const char *key, xpc_object_t value) {
			hash += xpc_hash_bytes(key, strlen(key)) * (xpc_hash(value) | 1);
			return true;
		});
	} else if (type != XPC_TYPE_NULL) {
		hash ^= (size_t)object;
	}
	return hash;
}

static void describe(FILE *to, xpc_object_t object, int deep)
{
	xpc_type_t type = xpc_get_type(object);

	if (object == XPC_BOOL_TRUE || object == XPC_BOOL_FALSE) {
		fprintf(to, "<bool: %p>: %s", object, xpc_bool_get_value(object) ? "true" : "false");
		return;
	}
	fprintf(to, "<%s: %p>", xpc_type_get_name(type), object);
	if (type == XPC_TYPE_INT64 || type == XPC_TYPE_DATE) {
		fprintf(to, ": %lld", ((struct number *)object)->whole);
	} else if (type == XPC_TYPE_UINT64) {
		fprintf(to, ": %llu", xpc_uint64_get_value(object));
	} else if (type == XPC_TYPE_DOUBLE) {
		fprintf(to, ": %f", xpc_double_get_value(object));
	} else if (type == XPC_TYPE_STRING) {
		fprintf(to, " { length = %zu, contents = \"%s\" }", xpc_string_get_length(object),
		    xpc_string_get_string_ptr(object));
	} else if (type == XPC_TYPE_DATA) {
		size_t length = xpc_data_get_length(object), shown = length < 32 ? length : 32;
		fprintf(to, ": { length = %zu bytes, contents = 0x", length);
		for (size_t at = 0; at < shown; at++) {
			fprintf(to, "%02x", ((const unsigned char *)xpc_data_get_bytes_ptr(object))[at]);
		}
		fprintf(to, "%s }", shown < length ? "..." : "");
	} else if (type == XPC_TYPE_UUID) {
		uuid_string_t text;
		uuid_unparse(xpc_uuid_get_bytes(object), text);
		fprintf(to, " %s", text);
	} else if (type == XPC_TYPE_ARRAY) {
		fprintf(to, " { count = %zu, capacity = %zu, contents =\n", xpc_array_get_count(object), array_of(object)->room);
		xpc_array_apply(object, ^bool(size_t index, xpc_object_t value) {
			fprintf(to, "%*s%zu: ", (deep + 1) * 4, "", index);
			describe(to, value, deep + 1);
			fputc('\n', to);
			return true;
		});
		fprintf(to, "%*s}", deep * 4, "");
	} else if (type == XPC_TYPE_DICTIONARY || type == XPC_TYPE_ERROR) {
		fprintf(to, " { count = %zu, contents =\n", xpc_dictionary_get_count(object));
		xpc_dictionary_apply(object, ^bool(const char *key, xpc_object_t value) {
			fprintf(to, "%*s\"%s\" => ", (deep + 1) * 4, "", key);
			describe(to, value, deep + 1);
			fputc('\n', to);
			return true;
		});
		fprintf(to, "%*s}", deep * 4, "");
	}
}

char *xpc_copy_description(xpc_object_t object)
{
	char *text = NULL;
	size_t length = 0;
	FILE *to = open_memstream(&text, &length);

	if (to == NULL) {
		xpc_misused("no memory for a description");
	}
	describe(to, object, 0);
	fclose(to);
	return text;
}
