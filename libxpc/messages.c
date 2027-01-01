// SPDX-License-Identifier: Apache-2.0
// A dictionary as one message of the kernel's, and back. The bytes of bytes.m go in the message itself, after the
// rights that are in the dictionary.
#include "messages.h"
#include <stdlib.h>
#include <string.h>

// A message that carries rights. Without any it has the number 0 there, and is the same otherwise.
struct laid_out {
	mach_msg_header_t header;
	mach_msg_body_t body;
	mach_msg_port_descriptor_t rights[];
};
_Static_assert(sizeof(mach_msg_port_descriptor_t) == 12, "a right is not as long as it was");

static size_t start(uint32_t count)
{
	return sizeof(struct laid_out) + count * sizeof(mach_msg_port_descriptor_t) + sizeof(uint32_t);
}

mach_port_t xpc_new_port(mach_port_options_t *options)
{
	mach_port_t port;

	if (mach_port_construct(mach_task_self(), options, 0, &port) != KERN_SUCCESS) {
		xpc_misused("no port can be made");
	}
	return port;
}

mach_port_t xpc_kept_port(mach_port_t port)
{
	// A port that is gone is kept as well: its name must not become another's.
	if (mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_SEND, 1) == KERN_INVALID_RIGHT) {
		mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_DEAD_NAME, 1);
	}
	return port;
}

struct packed xpc_pack(xpc_object_t message)
{
	struct carried rights[MOST_CARRIED];
	struct packed made = {};
	size_t before = start(MOST_CARRIED), length;
	uint32_t count = 0;

	if (!xpc_is(message, XPC_TYPE_DICTIONARY)) {
		xpc_misused("only a dictionary can be sent");
	}
	// The bytes are put behind room for the most rights, and what is not used of it is at the start.
	char *memory = xpc_to_bytes(message, before, &length, rights, &count);
	if (memory == NULL || length > UINT32_MAX - before) {
		xpc_misused("the message has a value that cannot be sent");
	}
	struct laid_out *laid = (struct laid_out *)(memory + before - start(count));
	memset(laid, 0, start(count));
	laid->header.msgh_bits = MACH_MSGH_BITS_COMPLEX;
	laid->header.msgh_size = (mach_msg_size_t)(start(count) + length);
	laid->body.msgh_descriptor_count = count;
	for (uint32_t at = 0; at < count; at++) {
		laid->rights[at].name = rights[at].name;
		laid->rights[at].disposition = rights[at].how;
		laid->rights[at].type = MACH_MSG_PORT_DESCRIPTOR;
	}
	*(uint32_t *)&laid->rights[count] = (uint32_t)length;
	if (count == 0) {
		laid->header.msgh_bits = 0;
	}
	made.memory = memory;
	made.header = &laid->header;
	made.message = xpc_retain(message);
	made.number = SAYS_MESSAGE;
	// The answer goes where the message said, whatever connection it is sent over.
	struct origin *origin = ((struct _xpc_dictionary_s *)message)->origin;
	if (origin != NULL && origin->is_answer) {
		made.answer_to = origin->answer_to;
		origin->answer_to = MACH_PORT_NULL;
	}
	return made;
}

// The rights to receive that the message had are the other's now.
static void left(xpc_object_t value)
{
	if (xpc_is(value, XPC_TYPE_MACH_RECV)) {
		((struct right *)value)->port = MACH_PORT_NULL;
	} else if (xpc_is(value, XPC_TYPE_DICTIONARY)) {
		struct _xpc_dictionary_s *dictionary = (struct _xpc_dictionary_s *)value;
		for (size_t at = 0; at < dictionary->count; at++) {
			left(dictionary->entries[at].value);
		}
	} else if (xpc_is(value, XPC_TYPE_ARRAY)) {
		struct array *array = (struct array *)value;
		for (size_t at = 0; at < array->count; at++) {
			left(array->values[at]);
		}
	}
}

static kern_return_t send_packed(struct packed *packed, mach_port_t to, mach_port_t answer, mach_msg_option_t more)
{
	mach_msg_header_t *header = packed->header;
	mach_msg_type_name_t how = MACH_MSG_TYPE_COPY_SEND;

	header->msgh_id = packed->number;
	if (packed->answer_to != MACH_PORT_NULL) {
		to = packed->answer_to;
		how = MACH_MSG_TYPE_MOVE_SEND_ONCE;
		header->msgh_id = SAYS_ANSWER;
	}
	header->msgh_bits = MACH_MSGH_BITS_SET(how, answer ? MACH_MSG_TYPE_MAKE_SEND_ONCE : 0, 0,
	    MACH_MSGH_BITS_OTHER(header->msgh_bits));
	header->msgh_remote_port = to;
	header->msgh_local_port = answer;
	kern_return_t result = mach_msg(header, MACH_SEND_MSG | more, header->msgh_size, 0, MACH_PORT_NULL,
	    MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
	if (result == KERN_SUCCESS) {
		packed->answer_to = MACH_PORT_NULL;
		left(packed->message);
	}
	return result;
}

kern_return_t xpc_send_packed(struct packed *packed, mach_port_t to, mach_port_t answer)
{
	return send_packed(packed, to, answer, 0);
}

kern_return_t xpc_send_or_not(struct packed *packed, mach_port_t to)
{
	return send_packed(packed, to, MACH_PORT_NULL, MACH_SEND_TIMEOUT);
}

void xpc_end_packed(struct packed *packed)
{
	if (packed->answer_to != MACH_PORT_NULL) {
		mach_port_deallocate(mach_task_self(), packed->answer_to);
	}
	free(packed->memory);
	xpc_release(packed->message);
}

void xpc_forget_origin(struct origin *origin)
{
	if (origin == NULL) {
		return;
	}
	if (origin->answer_to != MACH_PORT_NULL) {
		// The one who waits for the answer is told by the kernel that none comes.
		mach_port_deallocate(mach_task_self(), origin->answer_to);
	}
	if (origin->remote != NULL) {
		xpc_release((xpc_object_t)origin->remote);
	}
	free(origin);
}

kern_return_t xpc_receive(mach_port_t port, mach_msg_option_t options, struct received *got)
{
	union {
		mach_msg_header_t header;
		char bytes[4096];
	} few;
	mach_msg_header_t *header = &few.header;
	mach_msg_size_t room = sizeof(few);
	kern_return_t result;

	*got = (struct received){};
	options |= MACH_RCV_MSG | MACH_RCV_LARGE | MACH_RCV_TRAILER_TYPE(MACH_MSG_TRAILER_FORMAT_0) |
	    MACH_RCV_TRAILER_ELEMENTS(MACH_RCV_TRAILER_AUDIT);
	while ((result = mach_msg(header, options, 0, room, port, 0, MACH_PORT_NULL)) == MACH_RCV_TOO_LARGE) {
		room = header->msgh_size + MAX_TRAILER_SIZE;
		if (header != &few.header) {
			free(header);
		}
		header = malloc(room);
		if (header == NULL) {
			xpc_misused("no memory for a message of %u bytes", room);
		}
	}
	if (result != KERN_SUCCESS) {
		if (header != &few.header) {
			free(header);
		}
		return result;
	}
	mach_msg_audit_trailer_t *trailer =
	    (mach_msg_audit_trailer_t *)((char *)header + round_msg(header->msgh_size));
	got->number = header->msgh_id;
	got->sender = trailer->msgh_audit;
	// The kernel itself is process 0. Anyone may send a message with one of its numbers.
	if (trailer->msgh_audit.val[5] == 0) {
		if (got->number == MACH_NOTIFY_DEAD_NAME) {
			got->gone = ((mach_dead_name_notification_t *)header)->not_port;
			// The notice has one more of it.
			mach_port_deallocate(mach_task_self(), got->gone);
		} else if (got->number == MACH_NOTIFY_PORT_DESTROYED) {
			got->returned = ((mach_port_destroyed_notification_t *)header)->not_port.name;
		}
	} else if (got->number == SAYS_MESSAGE || got->number == SAYS_ANSWER || got->number == SAYS_HELLO) {
		struct laid_out *laid = (struct laid_out *)header;
		struct carried rights[MOST_CARRIED];
		uint32_t count = 0, size = header->msgh_size;
		bool is_right = size >= start(0);
		if (is_right) {
			count = laid->body.msgh_descriptor_count;
			is_right = count <= MOST_CARRIED && size >= start(count) &&
			    ((header->msgh_bits & MACH_MSGH_BITS_COMPLEX) != 0) == (count != 0);
		}
		for (uint32_t at = 0; is_right && at < count; at++) {
			is_right = laid->rights[at].type == MACH_MSG_PORT_DESCRIPTOR;
			rights[at] = (struct carried){laid->rights[at].name, laid->rights[at].disposition};
		}
		uint32_t length = is_right ? *(uint32_t *)&laid->rights[count] : 0;
		if (is_right && length <= size - start(count)) {
			got->message = xpc_from_bytes(&((uint32_t *)&laid->rights[count])[1], length, rights, count);
			for (uint32_t at = 0; at < count; at++) {
				laid->rights[at].name = rights[at].name; // 0 where a value has it now.
			}
		}
		if (got->message != NULL && !xpc_is(got->message, XPC_TYPE_DICTIONARY)) {
			xpc_release(got->message);
			got->message = NULL;
		}
		if (got->message != NULL) {
			struct origin *origin = calloc(1, sizeof(*origin));
			if (origin == NULL) {
				xpc_misused("no memory for a message");
			}
			origin->sender = got->sender;
			if (MACH_MSGH_BITS_REMOTE(header->msgh_bits) == MACH_MSG_TYPE_PORT_SEND_ONCE) {
				origin->answer_to = header->msgh_remote_port;
				header->msgh_remote_port = MACH_PORT_NULL;
				header->msgh_bits &= ~(mach_msg_bits_t)MACH_MSGH_BITS_REMOTE_MASK;
			}
			((struct _xpc_dictionary_s *)got->message)->origin = origin;
		}
	}
	if (got->gone == MACH_PORT_NULL && got->returned == MACH_PORT_NULL) {
		mach_msg_destroy(header);
	}
	if (header != &few.header) {
		free(header);
	}
	return KERN_SUCCESS;
}

static struct origin *origin_of(xpc_object_t object)
{
	return xpc_is(object, XPC_TYPE_DICTIONARY) ? ((struct _xpc_dictionary_s *)object)->origin : NULL;
}

xpc_object_t xpc_dictionary_create_reply(xpc_object_t original)
{
	struct origin *origin = origin_of(original);

	if (origin == NULL || origin->is_answer || origin->answer_to == MACH_PORT_NULL) {
		return NULL;
	}
	xpc_object_t answer = xpc_dictionary_create_empty();
	struct origin *its = calloc(1, sizeof(*its));
	if (its == NULL) {
		xpc_misused("no memory for an answer");
	}
	*its = *origin;
	its->is_answer = true;
	if (its->remote != NULL) {
		xpc_retain((xpc_object_t)its->remote);
	}
	origin->answer_to = MACH_PORT_NULL;
	((struct _xpc_dictionary_s *)answer)->origin = its;
	return answer;
}

xpc_connection_t xpc_dictionary_get_remote_connection(xpc_object_t object)
{
	struct origin *origin = origin_of(object);

	return origin != NULL ? origin->remote : NULL;
}

bool xpc_dictionary_expects_reply(xpc_object_t object)
{
	struct origin *origin = origin_of(object);

	return origin != NULL && !origin->is_answer && origin->answer_to != MACH_PORT_NULL;
}

void xpc_dictionary_get_audit_token(xpc_object_t object, audit_token_t *token)
{
	struct origin *origin = origin_of(object);

	*token = origin != NULL ? origin->sender : (audit_token_t){};
}

kern_return_t xpc_port_ask(mach_port_t server, xpc_object_t message, xpc_object_t *answer)
{
	mach_port_options_t options = {.mpl.mpl_qlimit = 1, .flags = MPO_QLIMIT};
	struct packed packed = xpc_pack(message);
	mach_port_t port = xpc_new_port(&options);
	struct received got = {};

	*answer = NULL;
	kern_return_t result = xpc_send_packed(&packed, server, port);
	xpc_end_packed(&packed);
	if (result == KERN_SUCCESS) {
		result = xpc_receive(port, 0, &got);
	}
	mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, -1);
	if (result == KERN_SUCCESS && got.message == NULL) {
		result = MACH_RCV_PORT_DIED; // The other one let go of it without an answer.
	}
	*answer = got.message;
	return result;
}

kern_return_t xpc_port_receive(mach_port_t port, xpc_object_t *message, mach_port_t *returned)
{
	struct received got;
	kern_return_t result = xpc_receive(port, 0, &got);

	*message = got.message;
	if (returned != NULL) {
		*returned = got.returned;
	} else if (got.returned != MACH_PORT_NULL) {
		mach_port_mod_refs(mach_task_self(), got.returned, MACH_PORT_RIGHT_RECEIVE, -1);
	}
	return result == KERN_SUCCESS && got.message == NULL ? KERN_INVALID_VALUE : result;
}

kern_return_t xpc_port_answer(xpc_object_t answer)
{
	struct packed packed = xpc_pack(answer);
	kern_return_t result = packed.answer_to ? xpc_send_packed(&packed, 0, 0) : MACH_SEND_INVALID_DEST;

	xpc_end_packed(&packed);
	return result;
}

static xpc_object_t right_value(xpc_type_t type, mach_port_t port)
{
	struct right *made = xpc_new(type, sizeof(*made));

	made->port = port;
	return (xpc_object_t)made;
}

static void set_right(xpc_object_t dictionary, const char *key, xpc_type_t type, mach_port_t port)
{
	xpc_object_t value = right_value(type, port);

	xpc_dictionary_set_value(dictionary, key, value);
	xpc_release(value);
}

void xpc_dictionary_set_mach_send(xpc_object_t dictionary, const char *key, mach_port_t port)
{
	set_right(dictionary, key, XPC_TYPE_MACH_SEND, xpc_kept_port(port));
}

mach_port_t xpc_dictionary_copy_mach_send(xpc_object_t dictionary, const char *key)
{
	xpc_object_t value = xpc_dictionary_get_value(dictionary, key);

	return xpc_is(value, XPC_TYPE_MACH_SEND) ? xpc_kept_port(((struct right *)value)->port) : MACH_PORT_NULL;
}

void xpc_dictionary_set_mach_recv(xpc_object_t dictionary, const char *key, mach_port_t port)
{
	set_right(dictionary, key, XPC_TYPE_MACH_RECV, port);
}

mach_port_t xpc_dictionary_extract_mach_recv(xpc_object_t dictionary, const char *key)
{
	xpc_object_t value = xpc_dictionary_get_value(dictionary, key);
	mach_port_t port = MACH_PORT_NULL;

	if (xpc_is(value, XPC_TYPE_MACH_RECV)) {
		port = ((struct right *)value)->port;
		((struct right *)value)->port = MACH_PORT_NULL;
	}
	return port;
}
