// SPDX-License-Identifier: Apache-2.0
// The service that keeps what was copied. libxpc/pasteboard.c asks it, and pasteboard_messages.h says how.
//
// Nothing goes to a disk. Each user has pasteboards of their own.
#include "../libxpc/pasteboard_messages.h"
#include <bsm/libbsm.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xpc/private.h>

// How long who reads waits for a program that promised the data, in seconds.
#ifndef PATIENCE
#define PATIENCE 60
#endif

struct type {
	struct type *next;
	char *name;
	uint64_t flags;
	xpc_object_t data; // or NULL: promised
	xpc_object_t readers; // the answers that wait for a promise, or NULL
	uint64_t asked; // the last time that the promise was asked for
};

struct item {
	struct item *next;
	uint64_t number;
	struct type *types;
};

struct pasteboard {
	struct pasteboard *next;
	char *name;
	uid_t user;
	uint64_t count, last_item;
	struct item *items;
	xpc_connection_t owner; // who began the generation, or NULL if it has ended
};

static struct pasteboard *pasteboards;
static dispatch_queue_t queue;

static void *new_one(size_t size)
{
	void *one = calloc(1, size);

	if (one == NULL) {
		abort(); // launchd begins the service again.
	}
	return one;
}

static char *copy_of(const char *text)
{
	return strcpy(new_one(strlen(text) + 1), text);
}

static struct pasteboard *find_pasteboard(const char *name, uid_t user)
{
	struct pasteboard *it = pasteboards;

	while (it != NULL && (it->user != user || strcmp(it->name, name) != 0)) {
		it = it->next;
	}
	return it;
}

static struct item *find_item(struct pasteboard *it, uint64_t number)
{
	struct item *item = it->items;

	while (item != NULL && item->number != number) {
		item = item->next;
	}
	return item;
}

static struct type *find_type(struct item *item, const char *name)
{
	struct type *type = item->types;

	while (type != NULL && strcmp(type->name, name) != 0) {
		type = type->next;
	}
	return type;
}

static void send_answer(xpc_object_t answer, int error)
{
	xpc_dictionary_set_int64(answer, PASTEBOARD_ERROR, error);
	xpc_connection_send_message(xpc_dictionary_get_remote_connection(answer), answer);
}

// Those who wait for a promise get the data, or the error.
static void answer_readers(struct type *type, int error)
{
	xpc_object_t readers = type->readers;

	if (readers == NULL) {
		return;
	}
	type->readers = NULL;
	xpc_array_apply(readers, ^bool(size_t at, xpc_object_t answer) {
		if (error == 0) {
			xpc_dictionary_set_value(answer, PASTEBOARD_DATA, type->data);
		}
		send_answer(answer, error);
		return true;
	});
	xpc_release(readers);
}

static void free_type(struct type *type, int error)
{
	answer_readers(type, error);
	if (type->data != NULL) {
		xpc_release(type->data);
	}
	free(type->name);
	free(type);
}

static void say_ended(struct pasteboard *it)
{
	xpc_object_t message = xpc_dictionary_create_empty();

	xpc_dictionary_set_string(message, PASTEBOARD_SAY, PASTEBOARD_ENDED);
	xpc_dictionary_set_string(message, PASTEBOARD_NAME, it->name);
	xpc_dictionary_set_uint64(message, PASTEBOARD_COUNT, it->count);
	xpc_connection_send_message(it->owner, message);
	xpc_release(message);
}

static void empty(struct pasteboard *it)
{
	while (it->items != NULL) {
		struct item *item = it->items;
		it->items = item->next;
		while (item->types != NULL) {
			struct type *type = item->types;
			item->types = type->next;
			free_type(type, ESTALE);
		}
		free(item);
	}
	if (it->owner != NULL) {
		say_ended(it);
		xpc_release(it->owner);
		it->owner = NULL;
	}
}

// The program ended. What it gave stays, and what it only promised will not come any more.
static void owner_is_gone(xpc_connection_t owner)
{
	for (struct pasteboard *it = pasteboards; it != NULL; it = it->next) {
		if (it->owner != owner) {
			continue;
		}
		for (struct item *item = it->items; item != NULL; item = item->next) {
			for (struct type **at = &item->types; *at != NULL;) {
				struct type *type = *at;
				if (type->data != NULL) {
					at = &type->next;
				} else {
					*at = type->next;
					free_type(type, ENOENT);
				}
			}
		}
		xpc_release(it->owner);
		it->owner = NULL;
	}
}

static struct pasteboard *begin(struct pasteboard *it, const char *name, uid_t user, xpc_connection_t owner)
{
	if (it == NULL) {
		it = new_one(sizeof(*it));
		*it = (struct pasteboard){.next = pasteboards, .name = copy_of(name), .user = user};
		// Counts begin with the time, so that they are other ones than those before the service ended, and a
		// program that kept one sees that all is new.
		it->count = (uint64_t)time(NULL);
		pasteboards = it;
	}
	empty(it);
	it->count++;
	it->owner = (xpc_connection_t)xpc_retain((xpc_object_t)owner);
	return it;
}

static void remove_pasteboard(struct pasteboard *it)
{
	struct pasteboard **at = &pasteboards;

	empty(it);
	while (*at != it) {
		at = &(*at)->next;
	}
	*at = it->next;
	free(it->name);
	free(it);
}

static uint64_t add_item(struct pasteboard *it)
{
	struct item *item = new_one(sizeof(*item)), **at = &it->items;

	while (*at != NULL) {
		at = &(*at)->next;
	}
	*at = item;
	return item->number = ++it->last_item;
}

static void set_type(struct item *item, const char *name, xpc_object_t data, uint64_t flags)
{
	struct type **at = &item->types;

	while (*at != NULL && strcmp((*at)->name, name) != 0) {
		at = &(*at)->next;
	}
	struct type *type = *at;
	if (type == NULL) {
		type = *at = new_one(sizeof(*type));
		type->name = copy_of(name);
	}
	if (data != NULL) {
		xpc_retain(data);
	}
	if (type->data != NULL) {
		xpc_release(type->data);
	}
	type->data = data;
	type->flags = flags;
	if (data != NULL) {
		answer_readers(type, 0);
	}
}

static xpc_object_t list_of(struct pasteboard *it)
{
	xpc_object_t items = xpc_array_create_empty();

	for (struct item *item = it->items; item != NULL; item = item->next) {
		xpc_object_t one = xpc_dictionary_create_empty(), types = xpc_array_create_empty();
		for (struct type *type = item->types; type != NULL; type = type->next) {
			xpc_object_t its = xpc_dictionary_create_empty();
			xpc_dictionary_set_string(its, PASTEBOARD_TYPE, type->name);
			xpc_dictionary_set_bool(its, PASTEBOARD_PROMISED, type->data == NULL);
			xpc_dictionary_set_uint64(its, PASTEBOARD_FLAGS, type->flags);
			xpc_array_append_value(types, its);
			xpc_release(its);
		}
		xpc_dictionary_set_uint64(one, PASTEBOARD_ITEM, item->number);
		xpc_dictionary_set_value(one, PASTEBOARD_TYPES, types);
		xpc_array_append_value(items, one);
		xpc_release(types);
		xpc_release(one);
	}
	return items;
}

// Asks the program that promised the type to set it. Who reads waits until it did, until it says that it will not, or
// until it took too long.
static void ask_owner(struct pasteboard *it, struct item *item, struct type *type)
{
	static uint64_t last;
	xpc_object_t message = xpc_dictionary_create_empty();
	uint64_t asked = type->asked = ++last;

	xpc_dictionary_set_string(message, PASTEBOARD_SAY, PASTEBOARD_PROVIDE);
	xpc_dictionary_set_string(message, PASTEBOARD_NAME, it->name);
	xpc_dictionary_set_uint64(message, PASTEBOARD_COUNT, it->count);
	xpc_dictionary_set_uint64(message, PASTEBOARD_ITEM, item->number);
	xpc_dictionary_set_string(message, PASTEBOARD_TYPE, type->name);
	// By then the type may be another one, or not be there.
	void (^give_up)(int) = ^(int error) {
		for (struct pasteboard *one = pasteboards; one != NULL; one = one->next) {
			for (struct item *its = one->items; its != NULL; its = its->next) {
				for (struct type *now = its->types; now != NULL; now = now->next) {
					if (now->asked == asked) {
						answer_readers(now, error);
					}
				}
			}
		}
	};
	xpc_connection_send_message_with_reply(it->owner, message, queue, ^(xpc_object_t answer) { give_up(ENOENT); });
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, PATIENCE * NSEC_PER_SEC), queue, ^{ give_up(ETIMEDOUT); });
	xpc_release(message);
}

// The error, or -1 if the answer waits for a promise.
static int read_type(struct pasteboard *it, struct item *item, struct type *type, xpc_connection_t from,
    xpc_object_t answer)
{
	if (type->data != NULL) {
		xpc_dictionary_set_value(answer, PASTEBOARD_DATA, type->data);
		return 0;
	}
	if (it->owner == from) {
		return EINPROGRESS;
	}
	bool is_first = type->readers == NULL;
	if (is_first) {
		type->readers = xpc_array_create_empty();
	}
	xpc_array_append_value(type->readers, answer);
	if (is_first) {
		ask_owner(it, item, type);
	}
	return -1;
}

static int answer_question(xpc_connection_t from, xpc_object_t question, xpc_object_t answer)
{
	const char *what = xpc_dictionary_get_string(question, PASTEBOARD_ASK);
	const char *name = xpc_dictionary_get_string(question, PASTEBOARD_NAME);
	const char *type = xpc_dictionary_get_string(question, PASTEBOARD_TYPE);
	uint64_t count = xpc_dictionary_get_uint64(question, PASTEBOARD_COUNT);
	audit_token_t who;

	if (what == NULL || name == NULL || *name == 0) {
		return EINVAL;
	}
	xpc_dictionary_get_audit_token(question, &who);
	uid_t user = audit_token_to_euid(who);
	struct pasteboard *it = find_pasteboard(name, user);
	if (!strcmp(what, PASTEBOARD_BEGIN)) {
		it = begin(it, name, user, from);
		xpc_dictionary_set_uint64(answer, PASTEBOARD_COUNT, it->count);
		return 0;
	}
	if (!strcmp(what, PASTEBOARD_LIST)) {
		xpc_dictionary_set_uint64(answer, PASTEBOARD_COUNT, it != NULL ? it->count : 0);
		if (it != NULL && xpc_dictionary_get_bool(question, PASTEBOARD_ITEMS)) {
			xpc_object_t items = list_of(it);
			xpc_dictionary_set_value(answer, PASTEBOARD_ITEMS, items);
			xpc_release(items);
		}
		return 0;
	}
	if (!strcmp(what, PASTEBOARD_REMOVE)) {
		if (it != NULL) {
			remove_pasteboard(it);
		}
		return 0;
	}

	bool adds = !strcmp(what, PASTEBOARD_ADD), sets = !strcmp(what, PASTEBOARD_SET);
	if (!adds && (type == NULL || *type == 0 || (!sets && strcmp(what, PASTEBOARD_READ) != 0))) {
		return EINVAL;
	}
	if (it == NULL || it->count != count || ((adds || sets) && it->owner != from)) {
		return ESTALE;
	}
	if (adds) {
		xpc_dictionary_set_uint64(answer, PASTEBOARD_ITEM, add_item(it));
		return 0;
	}
	struct item *item = find_item(it, xpc_dictionary_get_uint64(question, PASTEBOARD_ITEM));
	if (item == NULL) {
		return ENOENT;
	}
	if (sets) {
		xpc_object_t data = xpc_dictionary_get_value(question, PASTEBOARD_DATA);
		if (data != NULL && xpc_get_type(data) != XPC_TYPE_DATA) {
			return EINVAL;
		}
		set_type(item, type, data, xpc_dictionary_get_uint64(question, PASTEBOARD_FLAGS));
		return 0;
	}
	struct type *its = find_type(item, type);
	return its != NULL ? read_type(it, item, its, from, answer) : ENOENT;
}

static void serve(xpc_connection_t from)
{
	xpc_connection_set_event_handler(from, ^(xpc_object_t question) {
		if (xpc_get_type(question) != XPC_TYPE_DICTIONARY) {
			owner_is_gone(from);
			return;
		}
		xpc_object_t answer = xpc_dictionary_create_reply(question);
		if (answer == NULL) {
			return; // It asks for nothing.
		}
		int error = answer_question(from, question, answer);
		if (error != -1) {
			send_answer(answer, error);
		}
		xpc_release(answer);
	});
	xpc_connection_activate(from);
}

int main(void)
{
	queue = dispatch_queue_create("pasteboards", DISPATCH_QUEUE_SERIAL);
	xpc_connection_t listener = xpc_connection_create_mach_service(PASTEBOARD_SERVICE, queue,
	    XPC_CONNECTION_MACH_SERVICE_LISTENER);

	xpc_connection_set_event_handler(listener, ^(xpc_object_t from) {
		if (xpc_get_type(from) == XPC_TYPE_CONNECTION) {
			xpc_connection_set_target_queue((xpc_connection_t)from, queue);
			serve((xpc_connection_t)from);
		} else {
			_exit(1); // The name is another's, and launchd may try again.
		}
	});
	xpc_connection_activate(listener);
	dispatch_main();
}
