/* SPDX-License-Identifier: Apache-2.0 */
/* What a program and pboard say to each other. A question has "ask" and "name", and "add", "set" and "read"
 * also "count", the generation that is meant. An answer has "error", a number of errno.h. */
#pragma once

#define PASTEBOARD_SERVICE "org.opengalapagos.pasteboard"

#define PASTEBOARD_ASK "ask"
#define PASTEBOARD_NAME "name"
#define PASTEBOARD_COUNT "count"
#define PASTEBOARD_ITEM "item"
#define PASTEBOARD_TYPE "type"
#define PASTEBOARD_ERROR "error"

/* Empties the pasteboard for who asks. Answers with "count". */
#define PASTEBOARD_BEGIN "begin"
/* One more item. Answers with "item". */
#define PASTEBOARD_ADD "add"
/* A type of an item, with its "data", or without: then it is promised. Maybe with "flags". */
#define PASTEBOARD_SET "set"
#define PASTEBOARD_DATA "data"
#define PASTEBOARD_FLAGS "flags"
/* Answers with "count" and, if "items" is true, with "items". */
#define PASTEBOARD_LIST "list"
#define PASTEBOARD_ITEMS "items"
#define PASTEBOARD_TYPES "types"
#define PASTEBOARD_PROMISED "promised"
/* Answers with "data". EINPROGRESS says that who asks has promised it. */
#define PASTEBOARD_READ "read"
/* Forgets the pasteboard. */
#define PASTEBOARD_REMOVE "remove"

/* What the service says by itself to who began the generation: that it is to set what it promised, and to answer
 * then; and that the generation is over. */
#define PASTEBOARD_SAY "say"
#define PASTEBOARD_PROVIDE "provide"
#define PASTEBOARD_ENDED "ended"
