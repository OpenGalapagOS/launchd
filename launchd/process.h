/* SPDX-License-Identifier: Apache-2.0 */
/* The processes of services. */
#pragma once
#include "system.h"

pid_t process_start(struct service *service, mach_port_t bootstrap, int *error);
void process_signal(pid_t process, int number, bool to_group);
