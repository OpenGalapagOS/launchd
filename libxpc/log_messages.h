/* SPDX-License-Identifier: Apache-2.0 */
/* What a program sends to logd. There is no answer. Who sent it the kernel says. */
#pragma once

#define LOG_SERVICE "org.opengalapagos.log"

/* Strings, of which only the first is always there. */
#define LOG_TEXT "text"
#define LOG_PROGRAM "program"
#define LOG_LIBRARY "library"
#define LOG_SUBSYSTEM "subsystem"
#define LOG_CATEGORY "category"
/* Numbers. The time is in nanoseconds from 1970 on, and "lost" is how many messages before this one had no room. */
#define LOG_LEVEL "level"
#define LOG_TIME "time"
#define LOG_THREAD "thread"
#define LOG_LOST "lost"
