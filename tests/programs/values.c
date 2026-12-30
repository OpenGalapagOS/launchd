// SPDX-License-Identifier: Apache-2.0
// The values that hold no others: what goes in comes out, and a value of another kind gives nothing.
#include <bench.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/xpc.h>


int bench_main(void)
{
	xpc_object_t value = xpc_int64_create(INT64_MIN);
	CHECK(xpc_get_type(value) == XPC_TYPE_INT64);
	SAME(xpc_int64_get_value(value), INT64_MIN);
	SAME(xpc_uint64_get_value(value), 0);
	CHECK(xpc_string_get_string_ptr(value) == NULL && xpc_data_get_bytes_ptr(value) == NULL);
	CHECK(xpc_uuid_get_bytes(value) == NULL && xpc_fd_dup(value) == -1 && !xpc_bool_get_value(value));
	CHECK(!strcmp(xpc_type_get_name(xpc_get_type(value)), "int64"));
	CHECK(xpc_retain(value) == value);
	xpc_release(value);
	SAME(xpc_int64_get_value(value), INT64_MIN);
	xpc_release(value);

	value = xpc_uint64_create(UINT64_MAX);
	CHECK(xpc_uint64_get_value(value) == UINT64_MAX && xpc_get_type(value) == XPC_TYPE_UINT64);
	xpc_release(value);
	value = xpc_double_create(-0.5);
	CHECK(xpc_double_get_value(value) == -0.5 && xpc_get_type(value) == XPC_TYPE_DOUBLE);
	xpc_release(value);
	value = xpc_date_create(-7);
	CHECK(xpc_date_get_value(value) == -7 && xpc_int64_get_value(value) == 0);
	xpc_release(value);

	// These are always there, however often they are let go.
	CHECK(xpc_bool_create(true) == XPC_BOOL_TRUE && xpc_bool_create(false) == XPC_BOOL_FALSE);
	CHECK(xpc_bool_get_value(XPC_BOOL_TRUE) && !xpc_bool_get_value(XPC_BOOL_FALSE));
	CHECK(xpc_get_type(XPC_BOOL_TRUE) == XPC_TYPE_BOOL && xpc_get_type(xpc_null_create()) == XPC_TYPE_NULL);
	for (int i = 0; i < 3; i++) {
		xpc_release(XPC_BOOL_TRUE);
		xpc_release(xpc_null_create());
		xpc_release(XPC_ERROR_CONNECTION_INVALID);
	}
	CHECK(xpc_bool_get_value(xpc_retain(XPC_BOOL_TRUE)));
	CHECK(xpc_get_type(XPC_ERROR_CONNECTION_INVALID) == XPC_TYPE_ERROR);
	CHECK(!strcmp(xpc_dictionary_get_string(XPC_ERROR_CONNECTION_INVALID, XPC_ERROR_KEY_DESCRIPTION),
	    "Connection invalid"));

	char text[] = "갈라파고스";
	value = xpc_string_create(text);
	text[0] = 'x';
	CHECK(!strcmp(xpc_string_get_string_ptr(value), "갈라파고스"));
	SAME(xpc_string_get_length(value), 15);
	xpc_release(value);
	value = xpc_string_create_with_format("%d and %s", 42, "more");
	CHECK(!strcmp(xpc_string_get_string_ptr(value), "42 and more"));
	SAME(xpc_string_get_length(value), 11);
	xpc_release(value);

	char part[4] = "";
	value = xpc_data_create("0123456789", 10);
	SAME(xpc_data_get_length(value), 10);
	SAME(xpc_data_get_bytes(value, part, 8, 4), 2);
	CHECK(!memcmp(part, "89\0", 4));
	SAME(xpc_data_get_bytes(value, part, 10, 1), 0);
	SAME(xpc_data_get_bytes(value, part, SIZE_MAX, 4), 0);
	xpc_release(value);
	value = xpc_data_create(NULL, 0);
	SAME(xpc_data_get_length(value), 0);
	xpc_release(value);
	dispatch_data_t two = dispatch_data_create_concat(
	    dispatch_data_create("ab", 2, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT),
	    dispatch_data_create("cd", 2, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT));
	value = xpc_data_create_with_dispatch_data(two);
	dispatch_release(two);
	CHECK(xpc_data_get_length(value) == 4 && !memcmp(xpc_data_get_bytes_ptr(value), "abcd", 4));
	xpc_release(value);

	const uuid_t uuid = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
	value = xpc_uuid_create(uuid);
	CHECK(!memcmp(xpc_uuid_get_bytes(value), uuid, sizeof(uuid)));
	char *said = xpc_copy_description(value);
	CHECK(strstr(said, "01020304-0506-0708-090A-0B0C0D0E0F10") != NULL && !strncmp(said, "<uuid: 0x", 9));
	free(said);
	xpc_release(value);

	// Values are compared by what they are.
	xpc_object_t one = xpc_double_create(0.0), other = xpc_double_create(-0.0), whole = xpc_int64_create(0);
	CHECK(xpc_equal(one, other) && xpc_hash(one) == xpc_hash(other) && !xpc_equal(one, whole));
	xpc_object_t same = xpc_copy(one);
	CHECK(xpc_equal(same, one));
	xpc_release(one);
	xpc_release(other);
	xpc_release(whole);
	CHECK(xpc_double_get_value(same) == 0.0);
	xpc_release(same);
	return bench_wrong;
}
