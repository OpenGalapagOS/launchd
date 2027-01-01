/* SPDX-License-Identifier: Apache-2.0 */
/* All the services there are, their ports, and who asks launchd for something. Everything happens on one queue. */
#pragma once
#include "service.h"

/* What is done to processes, which a test does itself. */
struct processes {
	/* Gives the process, or 0 and the reason in *error. The process finds launchd at `bootstrap`. */
	pid_t (*start)(struct service *service, mach_port_t bootstrap, int *error);
	void (*signal)(pid_t process, int number, bool to_group);
};

/* launchd answers at this port from now on. The port is to have a right to send too. */
void system_begin(const struct processes *processes, dispatch_queue_t queue, mach_port_t port);
/* Both on the queue. The first gives NULL, or why it cannot be. */
const char *system_load(xpc_object_t description);
void system_ended(pid_t process, int status);
/* Ends every service, and calls `then` when none runs any more. */
void system_end(dispatch_block_t then);
