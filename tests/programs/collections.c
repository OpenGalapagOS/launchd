// SPDX-License-Identifier: Apache-2.0
// Arrays and dictionaries.
#include <bench.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/xpc.h>

static void arrays(void)
{
	xpc_object_t array = xpc_array_create(NULL, 0), text = xpc_string_create("first");

	SAME(xpc_array_get_count(array), 0);
	xpc_array_append_value(array, text);
	xpc_release(text);
	for (int64_t i = 1; i < 100; i++) {
		xpc_array_set_int64(array, XPC_ARRAY_APPEND, i);
	}
	SAME(xpc_array_get_count(array), 100);
	CHECK(!strcmp(xpc_array_get_string(array, 0), "first"));
	CHECK(xpc_array_get_string(array, 1) == NULL && xpc_array_get_string(array, 100) == NULL);
	SAME(xpc_array_get_int64(array, 99), 99);
	SAME(xpc_array_get_int64(array, 100), 0);
	xpc_array_set_bool(array, 0, true);
	CHECK(xpc_array_get_bool(array, 0) && xpc_array_get_value(array, 0) == XPC_BOOL_TRUE);
	xpc_array_set_data(array, 1, "abc", 3);
	size_t length = 0;
	CHECK(!memcmp(xpc_array_get_data(array, 1, &length), "abc", 3) && length == 3);
	CHECK(xpc_array_get_data(array, 2, &length) == NULL && length == 0);

	__block int64_t sum = 0;
	CHECK(!xpc_array_apply(array, ^bool(size_t index, xpc_object_t value) {
		sum += xpc_int64_get_value(value);
		return index < 10;
	}));
	SAME(sum, 2 + 3 + 4 + 5 + 6 + 7 + 8 + 9 + 10);
	xpc_release(array);
}

static void dictionaries(void)
{
	const char *const keys[] = {"one", "two"};
	xpc_object_t values[] = {xpc_int64_create(1), xpc_string_create("2")};
	xpc_object_t dictionary = xpc_dictionary_create(keys, values, 2);
	char key[16];

	xpc_release(values[0]);
	xpc_release(values[1]);
	SAME(xpc_dictionary_get_count(dictionary), 2);
	SAME(xpc_dictionary_get_int64(dictionary, "one"), 1);
	CHECK(!strcmp(xpc_dictionary_get_string(dictionary, "two"), "2"));
	CHECK(xpc_dictionary_get_value(dictionary, "three") == NULL && !xpc_dictionary_get_bool(dictionary, "three"));
	SAME(xpc_dictionary_dup_fd(dictionary, "one"), -1);

	// As many as have their places looked up, and each found, changed and taken out again.
	for (int i = 0; i < 500; i++) {
		snprintf(key, sizeof(key), "key %d", i);
		xpc_dictionary_set_uint64(dictionary, key, i);
	}
	SAME(xpc_dictionary_get_count(dictionary), 502);
	for (int i = 0; i < 500; i += 2) {
		snprintf(key, sizeof(key), "key %d", i);
		xpc_dictionary_set_value(dictionary, key, NULL);
		CHECK(xpc_dictionary_get_value(dictionary, key) == NULL);
		snprintf(key, sizeof(key), "key %d", i + 1);
		SAME(xpc_dictionary_get_uint64(dictionary, key), i + 1);
		xpc_dictionary_set_double(dictionary, key, i);
		CHECK(xpc_dictionary_get_double(dictionary, key) == i);
	}
	SAME(xpc_dictionary_get_count(dictionary), 252);
	__block int seen = 0;
	CHECK(xpc_dictionary_apply(dictionary, ^bool(const char *name, xpc_object_t value) {
		seen += xpc_dictionary_get_value(dictionary, name) == value;
		return true;
	}));
	SAME(seen, 252);
	// A value given to itself is still there.
	xpc_dictionary_set_value(dictionary, "two", xpc_dictionary_get_value(dictionary, "two"));
	CHECK(!strcmp(xpc_dictionary_get_string(dictionary, "two"), "2"));
	xpc_release(dictionary);
}

static void both(void)
{
	xpc_object_t inner = xpc_array_create_empty(), one = xpc_dictionary_create_empty(),
	             other = xpc_dictionary_create_empty();

	xpc_array_set_string(inner, XPC_ARRAY_APPEND, "x");
	xpc_dictionary_set_value(one, "list", inner);
	xpc_dictionary_set_bool(one, "yes", true);
	xpc_dictionary_set_bool(other, "yes", true);
	CHECK(!xpc_equal(one, other));
	xpc_dictionary_set_value(other, "list", inner);
	// In whatever order they came.
	CHECK(xpc_equal(one, other) && xpc_hash(one) == xpc_hash(other));
	CHECK(xpc_dictionary_get_array(one, "list") == inner && xpc_dictionary_get_dictionary(one, "list") == NULL);

	// A copy goes all the way in.
	xpc_object_t copy = xpc_copy(one);
	CHECK(copy != one && xpc_equal(copy, one) && xpc_dictionary_get_value(copy, "list") != inner);
	xpc_array_set_string(inner, 0, "y");
	CHECK(!xpc_equal(copy, one) && !strcmp(xpc_array_get_string(xpc_dictionary_get_array(copy, "list"), 0), "x"));

	char *said = xpc_copy_description(one);
	CHECK(!strncmp(said, "<dictionary: 0x", 15) && strstr(said, "count = 2") && strstr(said, "\"list\" => <array: 0x"));
	CHECK(strstr(said, "contents = \"y\"") && strstr(said, "\"yes\" => <bool: 0x") && strstr(said, "true"));
	free(said);
	xpc_release(inner);
	xpc_release(one);
	xpc_release(other);
	xpc_release(copy);
}

int bench_main(void)
{
	arrays();
	dictionaries();
	both();
	return bench_wrong;
}
