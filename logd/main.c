// SPDX-License-Identifier: Apache-2.0
// The service that writes the log. libxpc/log.c sends the messages, and log_messages.h says what is in them.
#include "../libxpc/log_messages.h"
#include "files.h"
#include <bsm/libbsm.h>
#include <mach/mach.h>
#include <os/trace_private.h>
#include <servers/bootstrap.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xpc/private.h>

// Lines that wait for the file, so that a hundred messages are not a hundred writes.
static char *waiting;
static size_t waiting_length;

static void write_waiting(void)
{
	// With no room on the disk, or before the disk can be written, the message is lost. There is nobody to tell.
	log_write(waiting, waiting_length);
	free(waiting);
	waiting = NULL;
	waiting_length = 0;
}

static void take(xpc_object_t message)
{
	audit_token_t who;
	size_t length = 0;

	xpc_dictionary_get_audit_token(message, &who);
	char *line = log_line(message, audit_token_to_pid(who), &length);
	char *all = line != NULL ? realloc(waiting, waiting_length + length) : NULL;
	if (all != NULL) {
		memcpy(all + waiting_length, line, length);
		waiting = all;
		waiting_length += length;
	}
	free(line);
}

static bool has_message(mach_port_t port)
{
	mach_port_status_t status;
	mach_msg_type_number_t count = MACH_PORT_RECEIVE_STATUS_COUNT;

	return mach_port_get_attributes(mach_task_self(), port, MACH_PORT_RECEIVE_STATUS, (mach_port_info_t)&status,
	    &count) == KERN_SUCCESS && status.mps_msgcount != 0;
}

int main(void)
{
	dispatch_queue_t queue = dispatch_queue_create("log", DISPATCH_QUEUE_SERIAL);
	mach_port_limits_t limits = {.mpl_qlimit = MACH_PORT_QLIMIT_LARGE};
	mach_port_t port;

	// What the service itself logs would come back to it, and be logged again.
	os_trace_set_mode(OS_TRACE_MODE_DISABLE);
	if (bootstrap_check_in(bootstrap_port, LOG_SERVICE, &port) != KERN_SUCCESS) {
		return 1; // The name is another's, and launchd may try again.
	}
	mach_port_set_attributes(mach_task_self(), port, MACH_PORT_LIMITS_INFO, (mach_port_info_t)&limits,
	    MACH_PORT_LIMITS_INFO_COUNT);
	dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_MACH_RECV, port, 0, queue);
	dispatch_source_set_event_handler(source, ^{
		do {
			xpc_object_t message = NULL;
			if (xpc_port_receive(port, &message, NULL) == KERN_SUCCESS) {
				take(message);
				xpc_release(message);
			}
		} while (waiting_length < LOG_MOST / 8 && has_message(port));
		if (waiting != NULL) {
			write_waiting();
		}
	});
	dispatch_activate(source);
	dispatch_main();
}
