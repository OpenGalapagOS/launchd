// SPDX-License-Identifier: Apache-2.0
// Property lists, in XML and in the binary form, as values. launchd reads the descriptions of services with this,
// which it does before there is anything above libSystem. A file may be anybody's: whatever is wrong in it makes no
// value at all.
#include "internal.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEEPEST 100

// XML.

struct text {
	const char *at, *end;
};

static bool begins(const struct text *from, const char *with)
{
	size_t length = strlen(with);

	return (size_t)(from->end - from->at) >= length && memcmp(from->at, with, length) == 0;
}

static bool skip_past(struct text *from, const char *what)
{
	const char *found = memmem(from->at, (size_t)(from->end - from->at), what, strlen(what));

	if (found != NULL) {
		from->at = found + strlen(what);
	}
	return found != NULL;
}

// Passes what is between two elements. Whether that was right.
static bool skip_between(struct text *from)
{
	while (from->at < from->end) {
		if (strchr(" \t\r\n", *from->at) != NULL && *from->at != '\0') {
			from->at++;
		} else if (begins(from, "<!--")) {
			from->at += 4;
			if (!skip_past(from, "-->")) {
				return false;
			}
		} else if (begins(from, "<?")) {
			if (!skip_past(from, "?>")) {
				return false;
			}
		} else if (begins(from, "<!DOCTYPE")) {
			// One with declarations of its own is not a property list.
			const char *start = from->at;
			if (!skip_past(from, ">") || memchr(start, '[', (size_t)(from->at - start)) != NULL) {
				return false;
			}
		} else {
			break;
		}
	}
	return true;
}

struct tag {
	char name[16];
	bool closes, is_empty; // </name>, and <name/>
};

static bool take_tag(struct text *from, struct tag *tag)
{
	const char *end;
	size_t length = 0;

	if (!skip_between(from) || from->at == from->end || *from->at != '<') {
		return false;
	}
	end = memchr(from->at, '>', (size_t)(from->end - from->at));
	if (end == NULL) {
		return false;
	}
	const char *at = from->at + 1;
	tag->closes = *at == '/';
	at += tag->closes;
	while (at < end && strchr(" \t\r\n/", *at) == NULL) {
		if (length == sizeof(tag->name) - 1) {
			return false;
		}
		tag->name[length++] = *at++;
	}
	tag->name[length] = '\0';
	tag->is_empty = end[-1] == '/' && !tag->closes;
	from->at = end + 1;
	return length != 0;
}

static size_t put_character(char *to, uint32_t character)
{
	if (character < 0x80) {
		to[0] = (char)character;
		return 1;
	}
	size_t more = character < 0x800 ? 1 : character < 0x10000 ? 2 : 3;
	static const unsigned char first[] = {0, 0xC0, 0xE0, 0xF0};
	for (size_t at = more; at > 0; at--) {
		to[at] = (char)(0x80 | (character & 0x3F));
		character >>= 6;
	}
	to[0] = (char)(first[more] | character);
	return more + 1;
}

// What stands for a character, like &amp;. How long it is in the text, or 0 for none there is.
static size_t take_entity(const struct text *from, uint32_t *character)
{
	static const struct {
		const char *name;
		char is;
	} known[] = {{"&lt;", '<'}, {"&gt;", '>'}, {"&amp;", '&'}, {"&quot;", '"'}, {"&apos;", '\''}};

	for (size_t at = 0; at < sizeof(known) / sizeof(known[0]); at++) {
		if (begins(from, known[at].name)) {
			*character = (unsigned char)known[at].is;
			return strlen(known[at].name);
		}
	}
	if (!begins(from, "&#")) {
		return 0;
	}
	const char *at = from->at + 2;
	uint32_t base = at < from->end && *at == 'x' ? 16 : 10, number = 0;
	size_t digits = 0;
	for (at += base == 16; at < from->end && *at != ';'; at++, digits++) {
		static const char all[] = "0123456789abcdef";
		const char *digit = *at ? strchr(all, *at | (*at >= 'A' ? 0x20 : 0)) : NULL;
		if (digit == NULL || (uint32_t)(digit - all) >= base || number > 0x10FFFF) {
			return 0;
		}
		number = number * base + (uint32_t)(digit - all);
	}
	if (at == from->end || digits == 0 || number == 0 || number > 0x10FFFF || (number >= 0xD800 && number < 0xE000)) {
		return 0;
	}
	*character = number;
	return (size_t)(at + 1 - from->at);
}

// The text up to the end of the element, which the caller frees.
static char *take_text(struct text *from, const char *name)
{
	size_t length = 0;
	char *made = malloc((size_t)(from->end - from->at) + 1);

	while (made != NULL && from->at < from->end) {
		if (begins(from, "<![CDATA[")) {
			const char *start = from->at += 9;
			if (!skip_past(from, "]]>")) {
				break;
			}
			memcpy(made + length, start, (size_t)(from->at - 3 - start));
			length += (size_t)(from->at - 3 - start);
		} else if (begins(from, "<!--")) {
			if (!skip_past(from, "-->")) {
				break;
			}
		} else if (*from->at == '<') {
			struct tag tag;
			if (!take_tag(from, &tag) || !tag.closes || strcmp(tag.name, name) != 0) {
				break;
			}
			made[length] = '\0';
			return made;
		} else if (*from->at == '&') {
			uint32_t character;
			size_t passed = take_entity(from, &character);
			if (passed == 0) {
				break;
			}
			length += put_character(made + length, character);
			from->at += passed;
		} else if (*from->at == '\0') {
			break;
		} else {
			made[length++] = *from->at++;
		}
	}
	free(made);
	return NULL;
}

static xpc_object_t whole_number(const char *text)
{
	char *end;
	const char *digits = text + strspn(text, " \t\r\n");
	bool is_negative = *digits == '-';

	digits += *digits == '-' || *digits == '+';
	if (*digits < '0' || *digits > '9') {
		return NULL;
	}
	errno = 0;
	unsigned long long number = strtoull(digits, &end, digits[0] == '0' && (digits[1] | 0x20) == 'x' ? 16 : 10);
	if (errno != 0 || end[strspn(end, " \t\r\n")] != '\0' || (is_negative && number > 1ull << 63)) {
		return NULL;
	}
	return number > INT64_MAX && !is_negative ? xpc_uint64_create(number)
	    : xpc_int64_create((int64_t)(is_negative ? -number : number));
}

static xpc_object_t real_number(const char *text)
{
	char *end;
	double number = strtod(text, &end);

	return end != text && end[strspn(end, " \t\r\n")] == '\0' ? xpc_double_create(number) : NULL;
}

static xpc_object_t date(const char *text)
{
	struct tm its = {};
	const char *end = strptime(text, "%Y-%m-%dT%H:%M:%SZ", &its);

	return end != NULL && *end == '\0' ? xpc_date_create(timegm(&its) * (int64_t)NSEC_PER_SEC) : NULL;
}

static xpc_object_t data(char *text)
{
	static const char all[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	uint32_t bits = 0;
	size_t count = 0, length = 0, padding = 0;

	// The bytes are written over the letters, which are more.
	for (const char *at = text; *at != '\0'; at++) {
		const char *letter = strchr(all, *at);
		if (strchr(" \t\r\n", *at) != NULL) {
			continue;
		}
		padding += *at == '=';
		if ((letter == NULL && *at != '=') || (letter != NULL && padding != 0) || padding > 2) {
			return NULL;
		}
		bits = bits << 6 | (letter != NULL ? (uint32_t)(letter - all) : 0);
		if (++count % 4 == 0) {
			text[length++] = (char)(bits >> 16);
			text[length++] = (char)(bits >> 8);
			text[length++] = (char)bits;
		}
	}
	return count % 4 == 0 ? xpc_data_create(text, length - padding) : NULL;
}

static xpc_object_t take_element(struct text *from, const struct tag *tag, int deep);

static xpc_object_t take_members(struct text *from, bool has_keys, int deep)
{
	xpc_object_t made = has_keys ? xpc_dictionary_create_empty() : xpc_array_create_empty();
	const char *name = has_keys ? "dict" : "array";
	struct tag tag;

	while (take_tag(from, &tag)) {
		char *key = NULL;
		if (tag.closes) {
			if (strcmp(tag.name, name) != 0) {
				break;
			}
			return made;
		}
		if (has_keys) {
			if (strcmp(tag.name, "key") != 0) {
				break;
			}
			key = tag.is_empty ? strdup("") : take_text(from, "key");
			if (key == NULL || !take_tag(from, &tag)) {
				free(key);
				break;
			}
		}
		xpc_object_t value = take_element(from, &tag, deep + 1);
		if (value != NULL && has_keys) {
			xpc_dictionary_set_value(made, key, value);
		} else if (value != NULL) {
			xpc_array_append_value(made, value);
		}
		free(key);
		if (value == NULL) {
			break;
		}
		xpc_release(value);
	}
	xpc_release(made);
	return NULL;
}

// The element whose first tag was just read.
static xpc_object_t take_element(struct text *from, const struct tag *tag, int deep)
{
	const char *name = tag->name;
	bool is_dictionary = !strcmp(name, "dict");

	if (tag->closes || deep > DEEPEST) {
		return NULL;
	}
	if (is_dictionary || !strcmp(name, "array")) {
		if (tag->is_empty) {
			return is_dictionary ? xpc_dictionary_create_empty() : xpc_array_create_empty();
		}
		return take_members(from, is_dictionary, deep);
	}
	char *text = tag->is_empty ? strdup("") : take_text(from, name);
	xpc_object_t made = NULL;
	if (text == NULL) {
		return NULL;
	}
	if (!strcmp(name, "string")) {
		return xpc_string_create_no_copy(text);
	}
	if (!strcmp(name, "true") || !strcmp(name, "false")) {
		made = xpc_bool_create(name[0] == 't');
	} else if (!strcmp(name, "integer")) {
		made = whole_number(text);
	} else if (!strcmp(name, "real")) {
		made = real_number(text);
	} else if (!strcmp(name, "date")) {
		made = date(text);
	} else if (!strcmp(name, "data")) {
		made = data(text);
	}
	free(text);
	return made;
}

static xpc_object_t from_xml(const char *bytes, size_t length)
{
	struct text from = {bytes, bytes + length};
	struct tag tag;

	if (begins(&from, "\xEF\xBB\xBF")) {
		from.at += 3;
	}
	if (!take_tag(&from, &tag)) {
		return NULL;
	}
	bool is_inside = !strcmp(tag.name, "plist") && !tag.closes && !tag.is_empty;
	if (is_inside && !take_tag(&from, &tag)) {
		return NULL;
	}
	xpc_object_t made = take_element(&from, &tag, 0);
	if (made != NULL && is_inside && (!take_tag(&from, &tag) || !tag.closes || strcmp(tag.name, "plist") != 0)) {
		xpc_release(made);
		return NULL;
	}
	return made;
}

// The binary form: the objects, a table of where each is, and at the end 32 bytes that say where the table is. An
// object names others by their number in the table.

struct binary {
	const uint8_t *bytes;
	size_t table; // where it begins, and the objects end
	size_t offset_size, number_size;
	uint64_t count, root;
	size_t left; // how many more values may be made: a few bytes can name each other without an end
};

static uint64_t big_number(const uint8_t *at, size_t size)
{
	uint64_t number = 0;

	while (size-- > 0) {
		number = number << 8 | *at++;
	}
	return number;
}

static xpc_object_t utf16_string(const uint8_t *at, size_t count)
{
	char *text = malloc(count * 3 + 1);
	size_t length = 0;

	if (text == NULL) {
		return NULL;
	}
	for (size_t one = 0; one < count; one++) {
		uint32_t unit = (uint32_t)big_number(at + 2 * one, 2);
		if (unit >= 0xD800 && unit < 0xDC00 && one + 1 < count) {
			uint32_t next = (uint32_t)big_number(at + 2 * ++one, 2);
			unit = next >= 0xDC00 && next < 0xE000 ? 0x10000 + ((unit - 0xD800) << 10) + (next - 0xDC00) : 0;
		}
		if (unit == 0 || (unit >= 0xD800 && unit < 0xE000)) {
			free(text);
			return NULL;
		}
		length += put_character(text + length, unit);
	}
	text[length] = '\0';
	return xpc_string_create_no_copy(text);
}

static xpc_object_t take_object(struct binary *from, uint64_t number, int deep)
{
	if (number >= from->count || deep > DEEPEST || from->left == 0) {
		return NULL;
	}
	from->left--;
	uint64_t place = big_number(from->bytes + from->table + number * from->offset_size, from->offset_size);
	if (place < 8 || place >= from->table) {
		return NULL;
	}
	const uint8_t *at = from->bytes + place, *end = from->bytes + from->table;
	unsigned kind = *at >> 4, low = *at & 0xF;
	uint64_t count = low;
	at++;
	if (kind == 0) {
		return low == 8 || low == 9 ? xpc_bool_create(low == 9) : NULL;
	}
	if (kind >= 4 && low == 0xF) {
		// A count that is longer comes as a number of its own.
		if (at == end || *at >> 4 != 1 || (*at & 0xF) > 3 || (size_t)(end - at) < 1 + (1u << (*at & 0xF))) {
			return NULL;
		}
		size_t size = 1u << (*at & 0xF);
		count = big_number(at + 1, size);
		at += 1 + size;
	}
	size_t rest = (size_t)(end - at);
	if (kind == 1 && low <= 4 && rest >= 1u << low) {
		// Less than eight bytes have no sign. Sixteen are for what is more than a whole number with one has room for.
		if (low == 4) {
			return big_number(at, 8) == 0 ? xpc_uint64_create(big_number(at + 8, 8)) : NULL;
		}
		return xpc_int64_create((int64_t)big_number(at, 1u << low));
	}
	if ((kind == 2 && (low == 2 || low == 3) && rest >= 1u << low) || (kind == 3 && low == 3 && rest >= 8)) {
		union {
			uint64_t bits;
			double real;
		} eight = {big_number(at, 1u << low)};
		if (low == 2) {
			union {
				uint32_t bits;
				float real;
			} four = {(uint32_t)eight.bits};
			return xpc_double_create(four.real);
		}
		if (kind == 2) {
			return xpc_double_create(eight.real);
		}
		// Seconds from the start of 2001. The whole ones are apart, since a double has not enough digits for
		// nanoseconds from 1970 on.
		double whole = floor(eight.real);
		return fabs(whole + 978307200) < 9e9
		    ? xpc_date_create(((int64_t)whole + 978307200) * (int64_t)NSEC_PER_SEC +
		          llrint((eight.real - whole) * NSEC_PER_SEC)) : NULL;
	}
	if (kind == 4 && count <= rest) {
		return xpc_data_create(at, count);
	}
	if (kind == 5 && count <= rest && memchr(at, 0, count) == NULL) {
		return xpc_string_create_no_copy(strndup((const char *)at, count));
	}
	if (kind == 6 && count <= rest / 2) {
		return utf16_string(at, count);
	}
	size_t size = from->number_size;
	if ((kind != 0xA && kind != 0xD) || count > rest / size / (kind == 0xD ? 2 : 1)) {
		return NULL;
	}
	xpc_object_t made = kind == 0xD ? xpc_dictionary_create_empty() : xpc_array_create_empty();
	for (uint64_t one = 0; one < count; one++) {
		xpc_object_t key = kind == 0xD ? take_object(from, big_number(at + one * size, size), deep + 1) : NULL;
		const uint8_t *its = at + (kind == 0xD ? count + one : one) * size;
		xpc_object_t value = kind == 0xA || xpc_is(key, XPC_TYPE_STRING)
		    ? take_object(from, big_number(its, size), deep + 1) : NULL;
		if (value != NULL && key != NULL) {
			xpc_dictionary_set_value(made, xpc_string_get_string_ptr(key), value);
		} else if (value != NULL) {
			xpc_array_append_value(made, value);
		}
		if (key != NULL) {
			xpc_release(key);
		}
		if (value == NULL) {
			xpc_release(made);
			return NULL;
		}
		xpc_release(value);
	}
	return made;
}

static xpc_object_t from_binary(const uint8_t *bytes, size_t length)
{
	if (length < 8 + 1 + 1 + 32) {
		return NULL;
	}
	const uint8_t *last = bytes + length - 32;
	struct binary from = {
	    .bytes = bytes,
	    .offset_size = last[6],
	    .number_size = last[7],
	    .count = big_number(last + 8, 8),
	    .root = big_number(last + 16, 8),
	    .left = length * 16,
	};
	uint64_t table = big_number(last + 24, 8);
	if (from.offset_size < 1 || from.offset_size > 8 || from.number_size < 1 || from.number_size > 8 || table < 9 ||
	    table > length - 32 || from.count > (length - 32 - table) / from.offset_size) {
		return NULL;
	}
	from.table = table;
	return take_object(&from, from.root, 0);
}

xpc_object_t xpc_create_from_plist(const void *bytes, size_t length)
{
	return length >= 8 && memcmp(bytes, "bplist0", 7) == 0 ? from_binary(bytes, length) : from_xml(bytes, length);
}
