/* SPDX-License-Identifier: Apache-2.0 */
/* What was copied, which the service pboard keeps for all programs. AppKit's NSPasteboard calls this. Every function
 * may be called from any thread, and gives an error of errno.h or 0.
 *
 * A pasteboard has a name and, each time it is emptied, a new count. What is set between two counts is a generation,
 * and only the program that began one adds to it. A generation has items in their order, an item has types in
 * theirs, and a type has data, or the promise of the program to set it when somebody asks. */
#pragma once
#include <xpc/xpc.h>

__BEGIN_DECLS
XPC_ASSUME_NONNULL_BEGIN

/* Sets with xpc_pasteboard_set what was promised. On a queue of the library, or on the thread of who asks, if this
 * program reads its own promise. */
typedef void (^xpc_pasteboard_provide_t)(uint64_t count, uint64_t item, const char *type);
/* The generation is over, and its promises are not needed any more. Once, on a queue of the library. */
typedef void (^xpc_pasteboard_ended_t)(uint64_t count);

/* Empties the pasteboard, and begins a generation. */
XPC_EXPORT int xpc_pasteboard_begin(const char *name, xpc_pasteboard_provide_t _Nullable provide,
    xpc_pasteboard_ended_t _Nullable ended, uint64_t *count);
/* ESTALE, here and below: the generation is over. */
XPC_EXPORT int xpc_pasteboard_add_item(const char *name, uint64_t count, uint64_t *item);
/* Data, or NULL for a promise. `flags` are the caller's, and come back in the list. ENOENT: there is no such item. */
XPC_EXPORT int xpc_pasteboard_set(const char *name, uint64_t count, uint64_t item, const char *type,
    xpc_object_t _Nullable data, uint64_t flags);

/* The count as it is now. 0 if nobody has used the pasteboard. */
XPC_EXPORT int xpc_pasteboard_get_count(const char *name, uint64_t *count);
/* The items, each a dictionary with "item" and "types", an array of dictionaries with "type", "promised" and
 * "flags". NULL with an error. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_pasteboard_copy_items(const char *name, uint64_t *count,
    int *_Nullable error);
/* The data, which waits for the program that promised it. NULL with an error: ENOENT for what is not there or did not
 * come, ETIMEDOUT for a program that does not answer. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_pasteboard_copy_data(const char *name, uint64_t count,
    uint64_t item, const char *type, int *_Nullable error);
/* Forgets a pasteboard, as one with a name of its own that is not needed any more. */
XPC_EXPORT int xpc_pasteboard_remove(const char *name);

XPC_ASSUME_NONNULL_END
__END_DECLS
