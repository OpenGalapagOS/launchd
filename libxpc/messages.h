/* SPDX-License-Identifier: Apache-2.0 */
/* Dictionaries as messages of the kernel's. */
#pragma once
#include "internal.h"
#include <mach/notify.h>

/* What a message is, as its number. */
enum {
	SAYS_HELLO = 0x47580001, /* the first one: here is a port for you to receive at, and one to send to */
	SAYS_MESSAGE,
	SAYS_ANSWER,
};
/* A message that is ready to be sent, once. */
struct packed {
	void *memory;
	mach_msg_header_t *header;
	xpc_object_t message; /* It has the rights that the message names. */
	mach_msg_id_t number;
	mach_port_t answer_to;
};
struct received {
	mach_msg_id_t number;
	xpc_object_t message; /* NULL for one that has none, or a wrong one */
	mach_port_t gone;     /* the port that the kernel says is gone */
	mach_port_t returned; /* the port that it gives back */
	audit_token_t sender;
};

#pragma GCC visibility push(hidden)
mach_port_t xpc_new_port(mach_port_options_t *options);
/* One more right to send to a port. */
mach_port_t xpc_kept_port(mach_port_t port);
struct packed xpc_pack(xpc_object_t message);
/* Sends it to a port, or where the message it answers said. The answer to it comes to `answer`, if that is a port. */
kern_return_t xpc_send_packed(struct packed *packed, mach_port_t to, mach_port_t answer);
/* The same, unless it has to wait for room: MACH_SEND_TIMED_OUT. */
kern_return_t xpc_send_or_not(struct packed *packed, mach_port_t to);
void xpc_end_packed(struct packed *packed);
/* Takes the next message. The caller lets go of what is in it. */
kern_return_t xpc_receive(mach_port_t port, mach_msg_option_t options, struct received *got);
#pragma GCC visibility pop
