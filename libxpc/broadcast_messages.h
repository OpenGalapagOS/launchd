/* SPDX-License-Identifier: Apache-2.0 */
/* What a program and distnoted say to each other. A question has "ask", and an answer "error", a number of errno.h.
 * What the service passes on is a question to send without "ask". */
#pragma once

#define BROADCAST_SERVICE "org.opengalapagos.broadcast"

#define BROADCAST_ASK "ask"
#define BROADCAST_ERROR "error"
/* "name" alone. Without one it is for all names. */
#define BROADCAST_WATCH "watch"
#define BROADCAST_LEAVE "leave"
#define BROADCAST_NAME "name"
/* "name", and maybe the others. */
#define BROADCAST_SEND "send"
#define BROADCAST_OBJECT "object"
#define BROADCAST_INFO "info"
#define BROADCAST_FLAGS "flags"
