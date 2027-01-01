/* SPDX-License-Identifier: Apache-2.0 */
/* The settings of programs, which the service cfprefsd keeps in property lists. CoreFoundation's CFPreferences calls
 * this. Every function may be called from any thread. */
#pragma once
#include <xpc/xpc.h>

__BEGIN_DECLS
XPC_ASSUME_NONNULL_BEGIN

typedef struct xpc_settings_s *xpc_settings_t;

/* The settings of one file, by its whole path. NULL where there is no service, as before launchd runs it. They stay
 * for as long as the program runs. */
XPC_EXPORT xpc_settings_t _Nullable xpc_settings_open(const char *file);
/* One, or all in a dictionary of their own, as they are now: with what this program has set, and with what others
 * have. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_settings_copy_value(xpc_settings_t settings,
    const char *key);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_settings_copy_all(xpc_settings_t settings);
/* NULL takes it away. This program sees it at once, and the service gets it a moment later, with all others that were
 * set by then. */
XPC_EXPORT void xpc_settings_set_value(xpc_settings_t settings, const char *key, xpc_object_t _Nullable value);
/* Whether other users may read the file. They may not before this is called. */
XPC_EXPORT void xpc_settings_set_readable_by_all(xpc_settings_t settings, bool readable);
/* Waits until all that was set is in the file. An error of errno.h, for the first that went wrong since the last
 * call. */
XPC_EXPORT int xpc_settings_wait(xpc_settings_t settings);
/* A number that is another one each time the settings may be others than before. Asking is cheap. */
XPC_EXPORT uint64_t xpc_settings_get_version(xpc_settings_t settings);

XPC_ASSUME_NONNULL_END
__END_DECLS
