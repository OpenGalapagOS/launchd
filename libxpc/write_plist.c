// SPDX-License-Identifier: Apache-2.0
// Values as a property list in the binary form, which is what macOS keeps settings in. plist.c reads it.
//
// The file is a list of objects, of which the first is the value itself, then where each of them is, and 32 bytes that
// say how to read both. One that has others in it names them by their place in the list.
#include "internal.h"
#include <stdlib.h>
#include <string.h>

// An object of the list: a value, or the text of a key.
struct item {
	const char *key;
	xpc_object_t value;
	size_t first; // of those in it. A dictionary has its keys first, and then their values.
};
struct items {
	struct item *all;
	size_t count, room;
	bool is_wrong;
};
struct bytes {
	uint8_t *all;
	size_t count, room;
};

static void *grown(void *all, size_t *room, size_t wanted, size_t size)
{
	if (wanted > *room) {
		*room = wanted * 2;
		all = reallocf(all, *room * size);
		if (all == NULL) {
			xpc_misused("no memory for a property list");
		}
	}
	return all;
}

static void add(struct items *items, const char *key, xpc_object_t value)
{
	items->all = grown(items->all, &items->room, items->count + 1, sizeof(*items->all));
	items->all[items->count++] = (struct item){key, value, 0};
}

static void put(struct bytes *to, const void *bytes, size_t length)
{
	to->all = grown(to->all, &to->room, to->count + length, 1);
	memcpy(to->all + to->count, bytes, length);
	to->count += length;
}

// The last bytes of a number, the highest first.
static void put_number(struct bytes *to, uint64_t number, size_t size)
{
	uint64_t turned = __builtin_bswap64(number);

	put(to, (const uint8_t *)&turned + 8 - size, size);
}

static size_t size_of(uint64_t number)
{
	return number < 1 << 8 ? 1 : number < 1 << 16 ? 2 : number < 1ull << 32 ? 4 : 8;
}

// Kinds: 1 number, 2 real, 3 date, 4 bytes, 5 ASCII, 6 UTF-16, 0xA array, 0xD dictionary.
static void put_kind(struct bytes *to, uint8_t kind, size_t count)
{
	put_number(to, (uint64_t)kind << 4 | (count < 15 ? count : 15), 1);
	if (count >= 15) {
		size_t size = size_of(count);
		put_number(to, 0x10 | (uint64_t)__builtin_ctzl(size), 1);
		put_number(to, count, size);
	}
}

static void put_whole(struct bytes *to, uint64_t number, bool is_negative)
{
	if (number >> 63 && !is_negative) {
		put_number(to, 0x14, 1); // Eight bytes have a sign, so this takes sixteen.
		put_number(to, 0, 8);
		put_number(to, number, 8);
		return;
	}
	size_t size = size_of(number);
	put_number(to, 0x10 | (uint64_t)__builtin_ctzl(size), 1);
	put_number(to, number, size);
}

static void put_real(struct bytes *to, uint8_t kind, double real)
{
	union {
		double real;
		uint64_t bits;
	} eight = {real};
	put_number(to, (uint64_t)kind << 4 | 3, 1);
	put_number(to, eight.bits, 8);
}

// The next character of a text in UTF-8, or U+FFFD and one byte further where there is none.
static uint32_t next_character(const uint8_t **at)
{
	static const uint32_t least[] = {0, 0x80, 0x800, 0x10000};
	const uint8_t *from = *at;
	int more = *from < 0x80 ? 0 : *from >> 5 == 6 ? 1 : *from >> 4 == 14 ? 2 : *from >> 3 == 30 ? 3 : -1;
	uint32_t is = more == 0 ? *from : *from & (0x3Fu >> (more & 7));

	*at = from + 1;
	if (more < 0) {
		return 0xFFFD;
	}
	for (int one = 1; one <= more; one++) {
		if (from[one] >> 6 != 2) {
			return 0xFFFD;
		}
		is = is << 6 | (from[one] & 0x3F);
	}
	if (is < least[more] || is > 0x10FFFF || is >> 11 == 0x1B) {
		return 0xFFFD;
	}
	*at = from + 1 + more;
	return is;
}

static void put_text(struct bytes *to, const char *text)
{
	size_t length = strlen(text), units = 0;
	bool is_ascii = true;

	for (const uint8_t *at = (const uint8_t *)text; *at != 0;) {
		uint32_t character = next_character(&at);
		is_ascii &= character < 0x80;
		units += character > 0xFFFF ? 2 : 1;
	}
	put_kind(to, is_ascii ? 5 : 6, units);
	if (is_ascii) {
		put(to, text, length);
		return;
	}
	for (const uint8_t *at = (const uint8_t *)text; *at != 0;) {
		uint32_t character = next_character(&at);
		if (character > 0xFFFF) {
			put_number(to, 0xD7C0 + (character >> 10), 2);
			character = 0xDC00 | (character & 0x3FF);
		}
		put_number(to, character, 2);
	}
}

// Adds what is in an object to the list, behind all that is there.
static void open_item(struct items *items, size_t at)
{
	xpc_object_t value = items->all[at].value;

	items->all[at].first = items->count;
	if (xpc_is(value, XPC_TYPE_DICTIONARY)) {
		const struct _xpc_dictionary_s *all = (const void *)value;
		for (size_t one = 0; one < all->count; one++) {
			add(items, all->entries[one].key, NULL);
		}
		for (size_t one = 0; one < all->count; one++) {
			add(items, NULL, all->entries[one].value);
		}
	} else if (xpc_is(value, XPC_TYPE_ARRAY)) {
		const struct array *all = (const void *)value;
		for (size_t one = 0; one < all->count; one++) {
			add(items, NULL, all->values[one]);
		}
	}
}

static void put_item(struct bytes *to, struct items *items, size_t at, size_t name_size)
{
	struct item *item = &items->all[at];
	xpc_object_t value = item->value;

	if (item->key != NULL) {
		put_text(to, item->key);
		return;
	}
	xpc_type_t type = xpc_get_type(value);
	if (type == XPC_TYPE_DICTIONARY || type == XPC_TYPE_ARRAY) {
		bool has_keys = type == XPC_TYPE_DICTIONARY;
		size_t count = has_keys ? xpc_dictionary_get_count(value) : xpc_array_get_count(value);
		put_kind(to, has_keys ? 0xD : 0xA, count);
		for (size_t one = 0; one < (has_keys ? 2 : 1) * count; one++) {
			put_number(to, item->first + one, name_size);
		}
	} else if (type == XPC_TYPE_STRING) {
		put_text(to, xpc_string_get_string_ptr(value));
	} else if (type == XPC_TYPE_DATA) {
		put_kind(to, 4, xpc_data_get_length(value));
		put(to, xpc_data_get_bytes_ptr(value), xpc_data_get_length(value));
	} else if (type == XPC_TYPE_BOOL) {
		put_number(to, xpc_bool_get_value(value) ? 9 : 8, 1);
	} else if (type == XPC_TYPE_INT64) {
		put_whole(to, (uint64_t)xpc_int64_get_value(value), xpc_int64_get_value(value) < 0);
	} else if (type == XPC_TYPE_UINT64) {
		put_whole(to, xpc_uint64_get_value(value), false);
	} else if (type == XPC_TYPE_DOUBLE) {
		put_real(to, 2, xpc_double_get_value(value));
	} else if (type == XPC_TYPE_DATE) {
		// Whole seconds apart, as plist.c reads it.
		int64_t since = xpc_date_get_value(value), whole = since / (int64_t)NSEC_PER_SEC;
		put_real(to, 3, (double)(whole - 978307200) + (double)(since % (int64_t)NSEC_PER_SEC) / NSEC_PER_SEC);
	} else {
		items->is_wrong = true; // A property list has no such thing.
	}
}

void *xpc_create_plist(xpc_object_t value, size_t *length)
{
	struct items items = {};
	struct bytes made = {};

	add(&items, NULL, value);
	for (size_t at = 0; at < items.count; at++) {
		if (items.all[at].value != NULL) {
			open_item(&items, at);
		}
	}
	size_t name_size = size_of(items.count);
	uint64_t *places = calloc(items.count, sizeof(*places));
	if (places == NULL) {
		xpc_misused("no memory for a property list");
	}
	put(&made, "bplist00", 8);
	for (size_t at = 0; at < items.count; at++) {
		places[at] = made.count;
		put_item(&made, &items, at, name_size);
	}
	uint64_t table = made.count;
	size_t place_size = size_of(table);
	for (size_t at = 0; at < items.count; at++) {
		put_number(&made, places[at], place_size);
	}
	put_number(&made, 0, 6);
	put_number(&made, place_size, 1);
	put_number(&made, name_size, 1);
	put_number(&made, items.count, 8);
	put_number(&made, 0, 8);
	put_number(&made, table, 8);
	free(places);
	free(items.all);
	if (items.is_wrong) {
		free(made.all);
		return NULL;
	}
	*length = made.count;
	return made.all;
}
