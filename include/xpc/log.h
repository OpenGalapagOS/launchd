/* SPDX-License-Identifier: Apache-2.0 */
/* One message for the log, which the service logd writes. os_log(3), syslog(3) and asl(3) of libSystem call this. */
#pragma once
#include <xpc/xpc.h>

__BEGIN_DECLS

/* `level` is a number of os_log_type_t. All but the text may be NULL: what the message belongs to, and the file of the
 * library that it comes from. It does not wait. A message that the service has no room for is lost, and the next one
 * says how many were. False if there is no service. */
XPC_EXPORT bool xpc_log_send(uint8_t level, const char *subsystem, const char *category, const char *library,
    const char *text);

__END_DECLS
