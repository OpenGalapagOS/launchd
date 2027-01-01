/* SPDX-License-Identifier: Apache-2.0 */
/* The files that settings are in. An error is one of errno.h, or 0. */
#pragma once
#include <stdbool.h>
#include <xpc/private.h>

/* All that is in a file, as a dictionary. There is one with nothing in it where there is no file, and NULL with an
 * error. EFTYPE is for one that is no property list. */
xpc_object_t settings_read(const char *file, int *error);
/* Changes a file: what has null is taken away. The file is the old one or the new one at each moment. */
int settings_change(const char *file, xpc_object_t changes, bool is_for_all);
