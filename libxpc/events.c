// SPDX-License-Identifier: Apache-2.0
// Services that start others when something happens. launchd does not know LaunchEvents yet, so this is only what
// such a service needs to run: it is told at once that nobody asked before, and nobody asks later.
#include "internal.h"
#include <Block.h>
#include <errno.h>
#include <stdlib.h>

struct xpc_event_publisher_s {
	dispatch_queue_t queue;
	xpc_event_publisher_handler_t handler;
};

xpc_event_publisher_t xpc_event_publisher_create(const char *stream, dispatch_queue_t queue)
{
	xpc_event_publisher_t made = calloc(1, sizeof(*made));

	if (made == NULL) {
		xpc_misused("no memory for a publisher of events");
	}
	dispatch_retain(queue);
	made->queue = queue;
	return made;
}

void xpc_event_publisher_set_handler(xpc_event_publisher_t publisher, xpc_event_publisher_handler_t handler)
{
	publisher->handler = Block_copy(handler);
}

void xpc_event_publisher_set_error_handler(xpc_event_publisher_t publisher,
    xpc_event_publisher_error_handler_t handler) {}
void xpc_event_publisher_set_throttling(xpc_event_publisher_t publisher, uint64_t most) {}

void xpc_event_publisher_activate(xpc_event_publisher_t publisher)
{
	dispatch_async(publisher->queue, ^{
		if (publisher->handler != NULL) {
			publisher->handler(XPC_EVENT_PUBLISHER_ACTION_INITIAL_BARRIER, 0, NULL);
		}
	});
}

int xpc_event_publisher_fire_noboost(xpc_event_publisher_t publisher, uint64_t token, xpc_object_t payload)
{
	return ESRCH;
}

au_asid_t xpc_event_publisher_get_subscriber_asid(xpc_event_publisher_t publisher, uint64_t token) { return -1; }
bool xpc_get_service_identifier_for_token(uint64_t token, event_name_t label) { return false; }
xpc_object_t xpc_copy_entitlement_for_token(const char *name, audit_token_t *token) { return NULL; }
