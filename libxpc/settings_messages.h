/* SPDX-License-Identifier: Apache-2.0 */
/* What a program and cfprefsd say to each other. A question has "ask" and "file". An answer has "error", a number of
 * errno.h. */
#pragma once

#define SETTINGS_SERVICE "org.opengalapagos.settings"
/* The notification that a file was written: this and the file's path. */
#define SETTINGS_WRITTEN "org.opengalapagos.settings:"

#define SETTINGS_ASK "ask"
#define SETTINGS_FILE "file"
#define SETTINGS_ERROR "error"
/* Answers with "values". A file that is not there has none. */
#define SETTINGS_READ "read"
/* Changes what is in "values", of which null is taken away, and leaves the rest. With "for all" every user may read
 * the file. */
#define SETTINGS_WRITE "write"
#define SETTINGS_VALUES "values"
#define SETTINGS_FOR_ALL "for all"
