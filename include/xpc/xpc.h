/* SPDX-License-Identifier: Apache-2.0 */
/* The values that programs and services send each other. The names, the arguments and what a function does
 * are those Apple documents for macOS. This text and the code behind it were written for GalapagOS. */
#ifndef __XPC_H__
#define __XPC_H__

#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <bsm/audit.h>
#include <uuid/uuid.h>
#include <xpc/base.h>

/* Any value. In Objective-C and Swift it is an object, which the compiler keeps and lets go. */
#if OS_OBJECT_USE_OBJC
OS_OBJECT_DECL(xpc_object);
#define XPC_DECL(name) typedef xpc_object_t name##_t
#else
typedef void *xpc_object_t;
#define XPC_DECL(name) typedef struct _##name##_s *name##_t
#endif

__BEGIN_DECLS
XPC_ASSUME_NONNULL_BEGIN

/* What kind a value is: each kind is one of these, and two are compared as pointers. */
typedef const struct _xpc_type_s *xpc_type_t;

XPC_DECL(xpc_connection);
XPC_DECL(xpc_endpoint);
typedef void (^xpc_handler_t)(xpc_object_t object);

XPC_EXPORT const struct _xpc_type_s _xpc_type_null;
#define XPC_TYPE_NULL (&_xpc_type_null)
XPC_EXPORT const struct _xpc_type_s _xpc_type_bool;
#define XPC_TYPE_BOOL (&_xpc_type_bool)
XPC_EXPORT const struct _xpc_type_s _xpc_type_int64;
#define XPC_TYPE_INT64 (&_xpc_type_int64)
XPC_EXPORT const struct _xpc_type_s _xpc_type_uint64;
#define XPC_TYPE_UINT64 (&_xpc_type_uint64)
XPC_EXPORT const struct _xpc_type_s _xpc_type_double;
#define XPC_TYPE_DOUBLE (&_xpc_type_double)
XPC_EXPORT const struct _xpc_type_s _xpc_type_date;
#define XPC_TYPE_DATE (&_xpc_type_date)
XPC_EXPORT const struct _xpc_type_s _xpc_type_data;
#define XPC_TYPE_DATA (&_xpc_type_data)
XPC_EXPORT const struct _xpc_type_s _xpc_type_string;
#define XPC_TYPE_STRING (&_xpc_type_string)
XPC_EXPORT const struct _xpc_type_s _xpc_type_uuid;
#define XPC_TYPE_UUID (&_xpc_type_uuid)
XPC_EXPORT const struct _xpc_type_s _xpc_type_fd;
#define XPC_TYPE_FD (&_xpc_type_fd)
XPC_EXPORT const struct _xpc_type_s _xpc_type_shmem;
#define XPC_TYPE_SHMEM (&_xpc_type_shmem)
XPC_EXPORT const struct _xpc_type_s _xpc_type_array;
#define XPC_TYPE_ARRAY (&_xpc_type_array)
XPC_EXPORT const struct _xpc_type_s _xpc_type_dictionary;
#define XPC_TYPE_DICTIONARY (&_xpc_type_dictionary)
XPC_EXPORT const struct _xpc_type_s _xpc_type_error;
#define XPC_TYPE_ERROR (&_xpc_type_error)
XPC_EXPORT const struct _xpc_type_s _xpc_type_connection;
#define XPC_TYPE_CONNECTION (&_xpc_type_connection)
XPC_EXPORT const struct _xpc_type_s _xpc_type_endpoint;
#define XPC_TYPE_ENDPOINT (&_xpc_type_endpoint)

XPC_EXPORT const struct _xpc_bool_s _xpc_bool_true;
XPC_EXPORT const struct _xpc_bool_s _xpc_bool_false;
#define XPC_BOOL_TRUE XPC_GLOBAL_OBJECT(_xpc_bool_true)
#define XPC_BOOL_FALSE XPC_GLOBAL_OBJECT(_xpc_bool_false)

/* What a connection gives its handler in place of a message when something happened to it. */
XPC_EXPORT const struct _xpc_dictionary_s _xpc_error_connection_interrupted;
XPC_EXPORT const struct _xpc_dictionary_s _xpc_error_connection_invalid;
XPC_EXPORT const struct _xpc_dictionary_s _xpc_error_termination_imminent;
XPC_EXPORT const struct _xpc_dictionary_s _xpc_error_peer_code_signing_requirement;
#define XPC_ERROR_CONNECTION_INTERRUPTED XPC_GLOBAL_OBJECT(_xpc_error_connection_interrupted)
#define XPC_ERROR_CONNECTION_INVALID XPC_GLOBAL_OBJECT(_xpc_error_connection_invalid)
#define XPC_ERROR_TERMINATION_IMMINENT XPC_GLOBAL_OBJECT(_xpc_error_termination_imminent)
#define XPC_ERROR_PEER_CODE_SIGNING_REQUIREMENT XPC_GLOBAL_OBJECT(_xpc_error_peer_code_signing_requirement)
/* The key of an error's text. */
XPC_EXPORT const char *const _xpc_error_key_description;
#define XPC_ERROR_KEY_DESCRIPTION _xpc_error_key_description

/* Every value. A function with create or copy in its name gives one that the caller lets go. */
XPC_EXPORT xpc_object_t xpc_retain(xpc_object_t object);
XPC_EXPORT void xpc_release(xpc_object_t object);
#if OS_OBJECT_USE_OBJC_RETAIN_RELEASE
#undef xpc_retain
#undef xpc_release
#define xpc_retain(object) ({ xpc_object_t _xpc_kept = (object); [_xpc_kept retain]; })
#define xpc_release(object) ({ xpc_object_t _xpc_left = (object); [_xpc_left release]; })
#endif
XPC_EXPORT xpc_type_t xpc_get_type(xpc_object_t object);
XPC_EXPORT const char *xpc_type_get_name(xpc_type_t type);
/* A copy of an array or a dictionary has copies of what is in it. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_copy(xpc_object_t object);
XPC_EXPORT bool xpc_equal(xpc_object_t one, xpc_object_t other);
XPC_EXPORT size_t xpc_hash(xpc_object_t object);
/* The caller frees the text. It is for people, and its form may change. */
XPC_EXPORT char *xpc_copy_description(xpc_object_t object);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_null_create(void);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_bool_create(bool value);
XPC_EXPORT bool xpc_bool_get_value(xpc_object_t object);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_int64_create(int64_t value);
XPC_EXPORT int64_t xpc_int64_get_value(xpc_object_t object);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_uint64_create(uint64_t value);
XPC_EXPORT uint64_t xpc_uint64_get_value(xpc_object_t object);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_double_create(double value);
XPC_EXPORT double xpc_double_get_value(xpc_object_t object);
/* A date is the nanoseconds since the start of 1970. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_date_create(int64_t value);
XPC_EXPORT int64_t xpc_date_get_value(xpc_object_t object);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_date_create_from_current(void);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_data_create(const void *_Nullable bytes, size_t length);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_data_create_with_dispatch_data(dispatch_data_t data);
XPC_EXPORT size_t xpc_data_get_length(xpc_object_t object);
XPC_EXPORT const void *_Nullable xpc_data_get_bytes_ptr(xpc_object_t object);
/* Copies from offset on, and says how much there was. */
XPC_EXPORT size_t xpc_data_get_bytes(xpc_object_t object, void *buffer, size_t offset, size_t length);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_string_create(const char *string);
XPC_EXPORT XPC_RETURNS_RETAINED XPC_PRINTF(1, 2) xpc_object_t xpc_string_create_with_format(const char *form, ...);
XPC_EXPORT XPC_RETURNS_RETAINED XPC_PRINTF(1, 0) xpc_object_t
xpc_string_create_with_format_and_arguments(const char *form, va_list arguments);
XPC_EXPORT size_t xpc_string_get_length(xpc_object_t object);
XPC_EXPORT const char *_Nullable xpc_string_get_string_ptr(xpc_object_t object);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_uuid_create(const uuid_t uuid);
XPC_EXPORT const uint8_t *_Nullable xpc_uuid_get_bytes(xpc_object_t object);

/* A file that is open, for another process too. Each dup gives a new number of it. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t _Nullable xpc_fd_create(int fd);
XPC_EXPORT int xpc_fd_dup(xpc_object_t object);
/* Memory that another process sees too. The caller unmaps what was mapped. */
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_shmem_create(void *region, size_t length);
XPC_EXPORT size_t xpc_shmem_map(xpc_object_t object, void *_Nullable *_Nonnull region);

/* An array. A place that is not there ends the program, except with xpc_array_get_ and a type, which
 * then give 0 or NULL as they do for a value of another type. */
#define XPC_ARRAY_APPEND ((size_t)-1)
typedef bool (^xpc_array_applier_t)(size_t index, xpc_object_t value);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t
xpc_array_create(const xpc_object_t _Nonnull *_Nullable objects, size_t count);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_array_create_empty(void);
XPC_EXPORT void xpc_array_set_value(xpc_object_t array, size_t index, xpc_object_t value);
XPC_EXPORT void xpc_array_append_value(xpc_object_t array, xpc_object_t value);
XPC_EXPORT size_t xpc_array_get_count(xpc_object_t array);
XPC_EXPORT xpc_object_t xpc_array_get_value(xpc_object_t array, size_t index);
XPC_EXPORT bool xpc_array_apply(xpc_object_t array, XPC_NOESCAPE xpc_array_applier_t applier);

/* A dictionary, of which every key is a string. To set NULL takes a key out. */
typedef bool (^xpc_dictionary_applier_t)(const char *key, xpc_object_t value);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_dictionary_create(
    const char *_Nonnull const *_Nullable keys, const xpc_object_t _Nullable *_Nullable values, size_t count);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_dictionary_create_empty(void);
XPC_EXPORT void xpc_dictionary_set_value(xpc_object_t dictionary, const char *key, xpc_object_t _Nullable value);
XPC_EXPORT xpc_object_t _Nullable xpc_dictionary_get_value(xpc_object_t dictionary, const char *key);
XPC_EXPORT size_t xpc_dictionary_get_count(xpc_object_t dictionary);
XPC_EXPORT bool xpc_dictionary_apply(xpc_object_t dictionary, XPC_NOESCAPE xpc_dictionary_applier_t applier);

/* The same with the value made or read in one step. */
XPC_EXPORT void xpc_array_set_bool(xpc_object_t array, size_t index, bool value);
XPC_EXPORT bool xpc_array_get_bool(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_int64(xpc_object_t array, size_t index, int64_t value);
XPC_EXPORT int64_t xpc_array_get_int64(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_uint64(xpc_object_t array, size_t index, uint64_t value);
XPC_EXPORT uint64_t xpc_array_get_uint64(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_double(xpc_object_t array, size_t index, double value);
XPC_EXPORT double xpc_array_get_double(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_date(xpc_object_t array, size_t index, int64_t value);
XPC_EXPORT int64_t xpc_array_get_date(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_data(xpc_object_t array, size_t index, const void *bytes, size_t length);
XPC_EXPORT const void *_Nullable xpc_array_get_data(xpc_object_t array, size_t index, size_t *_Nullable length);
XPC_EXPORT void xpc_array_set_string(xpc_object_t array, size_t index, const char *string);
XPC_EXPORT const char *_Nullable xpc_array_get_string(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_uuid(xpc_object_t array, size_t index, const uuid_t uuid);
XPC_EXPORT const uint8_t *_Nullable xpc_array_get_uuid(xpc_object_t array, size_t index);
XPC_EXPORT void xpc_array_set_fd(xpc_object_t array, size_t index, int fd);
XPC_EXPORT int xpc_array_dup_fd(xpc_object_t array, size_t index);
XPC_EXPORT xpc_object_t _Nullable xpc_array_get_array(xpc_object_t array, size_t index);
XPC_EXPORT xpc_object_t _Nullable xpc_array_get_dictionary(xpc_object_t array, size_t index);

/* The same with the value made or read in one step. */
XPC_EXPORT void xpc_dictionary_set_bool(xpc_object_t dictionary, const char *key, bool value);
XPC_EXPORT bool xpc_dictionary_get_bool(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_int64(xpc_object_t dictionary, const char *key, int64_t value);
XPC_EXPORT int64_t xpc_dictionary_get_int64(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_uint64(xpc_object_t dictionary, const char *key, uint64_t value);
XPC_EXPORT uint64_t xpc_dictionary_get_uint64(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_double(xpc_object_t dictionary, const char *key, double value);
XPC_EXPORT double xpc_dictionary_get_double(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_date(xpc_object_t dictionary, const char *key, int64_t value);
XPC_EXPORT int64_t xpc_dictionary_get_date(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_data(xpc_object_t dictionary, const char *key, const void *bytes, size_t length);
XPC_EXPORT const void *_Nullable xpc_dictionary_get_data(xpc_object_t dictionary, const char *key,
    size_t *_Nullable length);
XPC_EXPORT void xpc_dictionary_set_string(xpc_object_t dictionary, const char *key, const char *string);
XPC_EXPORT const char *_Nullable xpc_dictionary_get_string(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_uuid(xpc_object_t dictionary, const char *key, const uuid_t uuid);
XPC_EXPORT const uint8_t *_Nullable xpc_dictionary_get_uuid(xpc_object_t dictionary, const char *key);
XPC_EXPORT void xpc_dictionary_set_fd(xpc_object_t dictionary, const char *key, int fd);
XPC_EXPORT int xpc_dictionary_dup_fd(xpc_object_t dictionary, const char *key);
XPC_EXPORT xpc_object_t _Nullable xpc_dictionary_get_array(xpc_object_t dictionary, const char *key);
XPC_EXPORT xpc_object_t _Nullable xpc_dictionary_get_dictionary(xpc_object_t dictionary, const char *key);

XPC_ASSUME_NONNULL_END
__END_DECLS

#include <xpc/connection.h>

#endif /* __XPC_H__ */
