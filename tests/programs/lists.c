// SPDX-License-Identifier: Apache-2.0
// Property lists as values: the same one in both forms, and what is wrong in some way.
#include <bench.h>
#include <stdlib.h>
#include <string.h>
#include <xpc/private.h>

// clang-format off
// What Python's plistlib writes of the values that check() names.
static const unsigned char binary[] = {
    0x62, 0x70, 0x6c, 0x69, 0x73, 0x74, 0x30, 0x30, 0xdb, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x26, 0x2d, 0x2e, 0x2f, 0x30, 0x55,
    0x4c, 0x61, 0x62, 0x65, 0x6c, 0x51, 0x64, 0x55, 0x65, 0x6d, 0x70, 0x74, 0x79, 0x51, 0x66, 0x54,
    0x6c, 0x6f, 0x6e, 0x67, 0x54, 0x6d, 0x61, 0x6e, 0x79, 0x51, 0x6e, 0x51, 0x72, 0x51, 0x74, 0x54,
    0x74, 0x65, 0x78, 0x74, 0x54, 0x77, 0x68, 0x65, 0x6e, 0x5d, 0x6f, 0x72, 0x67, 0x2e, 0x65, 0x78,
    0x61, 0x6d, 0x70, 0x6c, 0x65, 0x2e, 0x61, 0x4f, 0x10, 0x14, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0xd0, 0x08,
    0x5f, 0x10, 0x28, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78,
    0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78,
    0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0x78, 0xaf, 0x10, 0x14, 0x12, 0x13,
    0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23,
    0x24, 0x25, 0x10, 0x00, 0x10, 0x01, 0x10, 0x02, 0x10, 0x03, 0x10, 0x04, 0x10, 0x05, 0x10, 0x06,
    0x10, 0x07, 0x10, 0x08, 0x10, 0x09, 0x10, 0x0a, 0x10, 0x0b, 0x10, 0x0c, 0x10, 0x0d, 0x10, 0x0e,
    0x10, 0x0f, 0x10, 0x10, 0x10, 0x11, 0x10, 0x12, 0x10, 0x13, 0xa7, 0x13, 0x27, 0x28, 0x29, 0x2a,
    0x2b, 0x2c, 0x13, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfb, 0x10, 0xff, 0x12, 0x00, 0x01,
    0x11, 0x70, 0x13, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x13, 0xc0, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x23, 0x3f, 0xf8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x68,
    0xc1, 0x2c, 0x00, 0x20, 0xd8, 0x3d, 0xde, 0x00, 0x00, 0x20, 0x00, 0x3c, 0x00, 0x26, 0x00, 0x3e,
    0x33, 0x41, 0xc8, 0x73, 0x91, 0xff, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x1f, 0x00, 0x25, 0x00,
    0x27, 0x00, 0x2d, 0x00, 0x2f, 0x00, 0x34, 0x00, 0x39, 0x00, 0x3b, 0x00, 0x3d, 0x00, 0x3f, 0x00,
    0x44, 0x00, 0x49, 0x00, 0x57, 0x00, 0x6e, 0x00, 0x6f, 0x00, 0x70, 0x00, 0x9b, 0x00, 0xb2, 0x00,
    0xb4, 0x00, 0xb6, 0x00, 0xb8, 0x00, 0xba, 0x00, 0xbc, 0x00, 0xbe, 0x00, 0xc0, 0x00, 0xc2, 0x00,
    0xc4, 0x00, 0xc6, 0x00, 0xc8, 0x00, 0xca, 0x00, 0xcc, 0x00, 0xce, 0x00, 0xd0, 0x00, 0xd2, 0x00,
    0xd4, 0x00, 0xd6, 0x00, 0xd8, 0x00, 0xda, 0x00, 0xe2, 0x00, 0xeb, 0x00, 0xed, 0x00, 0xf2, 0x00,
    0xfb, 0x01, 0x0c, 0x01, 0x15, 0x01, 0x1e, 0x01, 0x1f, 0x01, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x39,
};
// clang-format on
static const char xml[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
    "<plist version=\"1.0\">\n"
    "<dict>\n"
    "	<key>Label</key>\n"
    "	<string>org.example.a</string>\n"
    "	<key>d</key>\n"
    "	<data>\n"
    "	AAECAwQFBgcICQoLDA0ODxAREhM=\n"
    "	</data>\n"
    "	<key>empty</key>\n"
    "	<dict/>\n"
    "	<key>f</key>\n"
    "	<false/>\n"
    "	<key>long</key>\n"
    "	<string>xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx</string>\n"
    "	<key>many</key>\n"
    "	<array>\n"
    "		<integer>0</integer>\n"
    "		<integer>1</integer>\n"
    "		<integer>2</integer>\n"
    "		<integer>3</integer>\n"
    "		<integer>4</integer>\n"
    "		<integer>5</integer>\n"
    "		<integer>6</integer>\n"
    "		<integer>7</integer>\n"
    "		<integer>8</integer>\n"
    "		<integer>9</integer>\n"
    "		<integer>10</integer>\n"
    "		<integer>11</integer>\n"
    "		<integer>12</integer>\n"
    "		<integer>13</integer>\n"
    "		<integer>14</integer>\n"
    "		<integer>15</integer>\n"
    "		<integer>16</integer>\n"
    "		<integer>17</integer>\n"
    "		<integer>18</integer>\n"
    "		<integer>19</integer>\n"
    "	</array>\n"
    "	<key>n</key>\n"
    "	<array>\n"
    "		<integer>1</integer>\n"
    "		<integer>-5</integer>\n"
    "		<integer>255</integer>\n"
    "		<integer>70000</integer>\n"
    "		<integer>1099511627776</integer>\n"
    "		<integer>9223372036854775813</integer>\n"
    "		<integer>-4611686018427387904</integer>\n"
    "	</array>\n"
    "	<key>r</key>\n"
    "	<real>1.5</real>\n"
    "	<key>t</key>\n"
    "	<true/>\n"
    "	<key>text</key>\n"
    "	<string>섬 😀 &lt;&amp;&gt;</string>\n"
    "	<key>when</key>\n"
    "	<date>2026-12-31T23:59:58Z</date>\n"
    "</dict>\n"
    "</plist>\n";

static xpc_object_t of(const char *text) { return xpc_create_from_plist(text, strlen(text)); }

static void check(xpc_object_t list)
{
	static const int64_t numbers[] = {1, -5, 255, 70000, 1ll << 40};

	CHECK(list != NULL && xpc_get_type(list) == XPC_TYPE_DICTIONARY);
	SAME(xpc_dictionary_get_count(list), 11);
	CHECK(!strcmp(xpc_dictionary_get_string(list, "Label"), "org.example.a"));
	CHECK(!strcmp(xpc_dictionary_get_string(list, "text"), "섬 😀 <&>"));
	SAME(strlen(xpc_dictionary_get_string(list, "long")), 40);
	xpc_object_t all = xpc_dictionary_get_array(list, "n");
	for (size_t at = 0; at < 5; at++) {
		SAME(xpc_array_get_int64(all, at), numbers[at]);
	}
	CHECK(xpc_array_get_uint64(all, 5) == (1ull << 63) + 5);
	SAME(xpc_array_get_int64(all, 6), -(1ll << 62));
	CHECK(xpc_dictionary_get_double(list, "r") == 1.5);
	CHECK(xpc_dictionary_get_bool(list, "t"));
	CHECK(xpc_get_type(xpc_dictionary_get_value(list, "f")) == XPC_TYPE_BOOL && !xpc_dictionary_get_bool(list, "f"));
	size_t length = 0;
	const unsigned char *data = xpc_dictionary_get_data(list, "d", &length);
	CHECK(length == 20 && data[0] == 0 && data[19] == 19);
	SAME(xpc_dictionary_get_date(list, "when"), 1798761598ll * 1000000000);
	SAME(xpc_array_get_count(xpc_dictionary_get_array(list, "many")), 20);
	SAME(xpc_array_get_int64(xpc_dictionary_get_array(list, "many"), 19), 19);
	SAME(xpc_dictionary_get_count(xpc_dictionary_get_dictionary(list, "empty")), 0);
}

int bench_main(void)
{
	xpc_object_t one = of(xml), other = xpc_create_from_plist(binary, sizeof(binary));
	check(one);
	check(other);
	CHECK(xpc_equal(one, other));
	// What is written is read as the same.
	size_t length = 0;
	void *written = xpc_create_plist(one, &length);
	xpc_object_t again = xpc_create_from_plist(written, length);
	CHECK(again != NULL && xpc_equal(one, again));
	xpc_release(again);
	free(written);
	again = xpc_array_create_empty();
	xpc_array_set_date(again, XPC_ARRAY_APPEND, 1798307200123456836);
	xpc_array_set_date(again, XPC_ARRAY_APPEND, -21692800300000000);
	for (int at = 0; at < 300; at++) { // more than one byte can name
		xpc_array_set_int64(again, XPC_ARRAY_APPEND, at - 150);
	}
	written = xpc_create_plist(again, &length);
	xpc_object_t read = xpc_create_from_plist(written, length);
	// A date is a double in the file. What that can hold comes back to the nanosecond, and is then always the same.
	CHECK(read != NULL && llabs(xpc_array_get_date(read, 0) - 1798307200123456836) < 100);
	CHECK(llabs(xpc_array_get_date(read, 1) + 21692800300000000) < 100);
	free(written);
	xpc_release(again);
	again = read;
	written = xpc_create_plist(again, &length);
	read = xpc_create_from_plist(written, length);
	CHECK(read != NULL && xpc_equal(again, read));
	xpc_release(read);
	free(written);
	xpc_array_set_uuid(again, XPC_ARRAY_APPEND, (uuid_t){1});
	CHECK(xpc_create_plist(again, &length) == NULL);
	xpc_release(again);
	xpc_release(one);
	xpc_release(other);

	// Less usual, and right.
	one = of("<dict><key>a</key><!-- a note --><string>x<![CDATA[<y>]]>&#44;&#xD55C;</string><key/><true></true>"
	         "<key>h</key><integer> 0x1F </integer></dict>");
	CHECK(one != NULL && !strcmp(xpc_dictionary_get_string(one, "a"), "x<y>,한"));
	CHECK(xpc_dictionary_get_bool(one, "") && xpc_dictionary_get_int64(one, "h") == 31);
	xpc_release(one);

	static const char *const wrong[] = {
	    "", "text", "<plist>", "<plist></plist>", "<dict>", "<dict><key>a</key></dict>", "<dict><string>a</string></dict>",
	    "<array><string>a</array>", "<string>&none;</string>", "<string>&#0;</string>", "<string>&#xD800;</string>",
	    "<integer>1a</integer>", "<integer></integer>", "<integer>99999999999999999999</integer>",
	    "<integer>-9999999999999999999</integer>", "<data>A</data>", "<data>=AAA</data>", "<date>today</date>",
	    "<real>x</real>", "<other/>", "<plist><true/>", "<plist><true/><true/></plist>",
	    "<!DOCTYPE plist [<!ENTITY a \"b\">]><plist><true/></plist>", "<!-- <true/>", "<averyveryverylongname/>",
	};
	for (size_t at = 0; at < sizeof(wrong) / sizeof(wrong[0]); at++) {
		one = of(wrong[at]);
		if (one != NULL) {
			printf("%s is taken for a list\n", wrong[at]);
		}
		CHECK(one == NULL);
	}
	char *deep = calloc(1, 7 * 2000 + 1);
	for (size_t at = 0; at < 2000; at++) {
		memcpy(deep + 7 * at, "<array>", 7);
	}
	CHECK(of(deep) == NULL);
	free(deep);

	// The binary one cut short or with a byte changed gives a list or none, and the program goes on.
	unsigned char *copy = malloc(sizeof(binary));
	for (size_t length = 0; length < sizeof(binary); length++) {
		memcpy(copy, binary, length);
		one = xpc_create_from_plist(copy, length);
		CHECK(one == NULL);
	}
	for (size_t at = 0; at < sizeof(binary); at++) {
		for (int change = 1; change < 256; change *= 2) {
			memcpy(copy, binary, sizeof(binary));
			copy[at] ^= (unsigned char)change;
			one = xpc_create_from_plist(copy, sizeof(binary));
			if (one != NULL) {
				xpc_release(one);
			}
		}
	}
	free(copy);
	// An array of itself, and arrays that name the next two times each.
	static const unsigned char itself[] = {'b', 'p', 'l', 'i', 's', 't', '0', '0', 0xA1, 0, 8, 0, 0, 0, 0, 0, 0, 1, 1,
	    0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10};
	CHECK(xpc_create_from_plist(itself, sizeof(itself)) == NULL);
	unsigned char twice[8 + 3 * 61 + 62 + 32] = "bplist00";
	for (size_t at = 0; at < 61; at++) {
		twice[8 + 3 * at] = at < 60 ? 0xA2 : 8;
		twice[9 + 3 * at] = twice[10 + 3 * at] = (unsigned char)(at + 1);
		twice[8 + 3 * 61 + at] = (unsigned char)(8 + 3 * at);
	}
	unsigned char *last = twice + sizeof(twice) - 32;
	last[6] = last[7] = 1;
	last[15] = 61;
	last[31] = 8 + 3 * 61;
	CHECK(xpc_create_from_plist(twice, sizeof(twice)) == NULL);
	return bench_wrong;
}
