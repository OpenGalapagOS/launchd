// SPDX-License-Identifier: Apache-2.0
// Values as bytes: what is written is read as it was, and bytes that are not whole are no value.
#include <bench.h>
#include <malloc/malloc.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/private.h>

static xpc_object_t everything(void)
{
	const uuid_t uuid = {9, 8, 7};
	xpc_object_t all = xpc_dictionary_create_empty(), list = xpc_array_create_empty();

	xpc_dictionary_set_bool(all, "bool", true);
	xpc_dictionary_set_int64(all, "int64", INT64_MIN);
	xpc_dictionary_set_uint64(all, "uint64", UINT64_MAX);
	xpc_dictionary_set_double(all, "double", 1.25);
	xpc_dictionary_set_date(all, "date", 1234567890123456789);
	xpc_dictionary_set_data(all, "data", "a\0b\0c", 5);
	xpc_dictionary_set_data(all, "no data", "", 0);
	xpc_dictionary_set_string(all, "string", "갈라파고스");
	xpc_dictionary_set_string(all, "", "");
	xpc_dictionary_set_uuid(all, "uuid", uuid);
	xpc_dictionary_set_value(all, "null", xpc_null_create());
	xpc_dictionary_set_value(all, "nothing in it", list);
	for (int i = 0; i < 20; i++) {
		xpc_array_set_int64(list, XPC_ARRAY_APPEND, i);
	}
	xpc_dictionary_set_value(all, "list", list);
	xpc_release(list);
	return all;
}

// Whatever is made is let go of, and nothing more.
static void none_left(void)
{
	malloc_statistics_t first, last;

	for (int round = 0; round < 60; round++) {
		if (round == 10) {
			malloc_zone_statistics(NULL, &first);
		}
		size_t length;
		xpc_object_t all = everything(), copy = xpc_copy(all);
		void *bytes = xpc_make_serialization(copy, &length);
		xpc_object_t back = xpc_create_from_serialization(bytes, length);
		CHECK(xpc_create_from_serialization(bytes, length - 4) == NULL);
		free(xpc_copy_description(back));
		free(bytes);
		xpc_release(back);
		xpc_release(copy);
		xpc_release(all);
	}
	malloc_zone_statistics(NULL, &last);
	SAME(last.size_in_use, first.size_in_use);
}

int bench_main(void)
{
	none_left();
	xpc_object_t all = everything();
	size_t length;
	unsigned char *bytes = xpc_make_serialization(all, &length);

	CHECK(bytes != NULL && length % 4 == 0);
	xpc_object_t back = xpc_create_from_serialization(bytes, length);
	CHECK(back != NULL && xpc_equal(all, back) && xpc_dictionary_get_count(back) == 13);
	xpc_release(back);

	// Cut anywhere, or with more behind.
	for (size_t cut = 0; cut < length; cut++) {
		void *part = malloc(cut);
		memcpy(part, bytes, cut);
		CHECK(xpc_create_from_serialization(part, cut) == NULL);
		free(part);
	}
	bytes = realloc(bytes, length + 4);
	memset(bytes + length, 0, 4);
	CHECK(xpc_create_from_serialization(bytes, length + 4) == NULL);

	// Every byte changed in turn. Many are values still, like another number. None may reach outside.
	int values = 0;
	for (size_t at = 0; at < length; at++) {
		const unsigned char before = bytes[at], other[] = {0, 1, 0x7f, 0x80, 0xff, before + 1, before - 1};
		for (size_t i = 0; i < sizeof(other); i++) {
			bytes[at] = other[i];
			back = xpc_create_from_serialization(bytes, length);
			if (back != NULL) {
				size_t again;
				void *written = xpc_make_serialization(back, &again);
				CHECK(written != NULL && again == length);
				free(written);
				xpc_release(back);
				values++;
			}
		}
		bytes[at] = before;
	}
	CHECK(values > 100 && values < 7 * (int)length);
	free(bytes);

	// One key two times.
	xpc_object_t two = xpc_dictionary_create_empty();
	xpc_dictionary_set_bool(two, "a", true);
	xpc_dictionary_set_bool(two, "b", true);
	bytes = xpc_make_serialization(two, &length);
	unsigned char *key = memchr(bytes, 'b', length);
	CHECK(key != NULL && (back = xpc_create_from_serialization(bytes, length)) != NULL);
	xpc_release(back);
	*key = 'a';
	CHECK(xpc_create_from_serialization(bytes, length) == NULL);
	free(bytes);
	xpc_release(two);

	// Values in each other, down to where it is too deep to be read.
	xpc_object_t deep = xpc_array_create_empty();
	int levels = 0;
	while ((bytes = xpc_make_serialization(deep, &length)) != NULL && levels < 1000) {
		CHECK((back = xpc_create_from_serialization(bytes, length)) != NULL);
		xpc_release(back);
		free(bytes);
		xpc_object_t outer = xpc_array_create(&deep, 1);
		xpc_release(deep);
		deep = outer;
		levels++;
	}
	CHECK(levels > 50 && levels < 1000 && length == 0);
	xpc_release(deep);

	// An array that says it has more than there is room for.
	const uint32_t many[] = {0x43505847, 1, 10, UINT32_MAX};
	CHECK(xpc_create_from_serialization(many, sizeof(many)) == NULL);
	CHECK(xpc_create_from_serialization("", 0) == NULL);
	xpc_release(all);
	return bench_wrong;
}
