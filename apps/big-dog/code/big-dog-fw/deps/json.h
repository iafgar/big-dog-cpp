#pragma once

// json.h - single-header JSON parser, DOM and writer (stb-style).
//
// Standalone: no base.h, no platform headers, no global state.
//
// Usage:
//   #define JSON_IMPLEMENTATION
//   #include "json.h"
//
// Optional configuration macros:
//   JSON_STATIC              makes the public API static (own symbols per TU).
//   JSON_MAX_DEPTH           maximum nesting depth (default 64).
//   JSON_NO_DEFAULT_ALLOCATOR  disables the built-in malloc/free allocator;
//                              a custom allocator is then required.
//
// All memory used by a json_document (values, strings, arrays, object members)
// comes from the provided json_allocator. json_document_destroy releases every
// block. The allocator receives (user, size, alignment); free receives the
// exact (user, ptr, size) used for allocation (free may be NULL for arena-like
// allocators).
//
// By default the parser is strict RFC 8259 (ISO/IEC 21778:2017): no comments,
// no trailing commas, no NaN or Infinity, no duplicate object keys, no trailing
// data, valid UTF-8, and an optional UTF-8 BOM at the start of the input.
// Lax extensions are opt-in flags passed to json_document_init(); strict mode
// is flags == 0. Strings are decoded to UTF-8 (including \uXXXX surrogate
// pairs) and may contain NUL bytes.
//
// Numbers keep the original literal text (so unknown values can be written
// back verbatim) and expose exact integer getters failing on range overflow.

#ifndef JSON_H
#define JSON_H

#include <stddef.h>
#include <stdint.h>

#ifdef JSON_STATIC
#define JSON_API static
#else
#define JSON_API extern
#endif

#ifndef JSON_MAX_DEPTH
#define JSON_MAX_DEPTH 64
#endif

typedef enum json_type
{
    JSON_TYPE_NONE = 0, // NULL pointer / invalid value
    JSON_TYPE_NULL,
    JSON_TYPE_BOOL,
    JSON_TYPE_NUMBER,
    JSON_TYPE_STRING,
    JSON_TYPE_ARRAY,
    JSON_TYPE_OBJECT,
} json_type;

typedef enum json_error_code
{
    JSON_OK = 0,
    JSON_ERROR_INVALID_ARGUMENT,
    JSON_ERROR_OUT_OF_MEMORY,
    JSON_ERROR_UNEXPECTED_END,
    JSON_ERROR_UNEXPECTED_CHAR,
    JSON_ERROR_TRAILING_DATA,
    JSON_ERROR_DEPTH,
    JSON_ERROR_STRING_ESCAPE,
    JSON_ERROR_STRING_CONTROL,
    JSON_ERROR_STRING_UTF8,
    JSON_ERROR_NUMBER,
    JSON_ERROR_DUPLICATE_KEY,
    JSON_ERROR_COMMENT,
} json_error_code;

// Opt-in parser extensions. Strict ISO/IEC 21778:2017 is JSON_FLAG_ISO_STRICT (0).
typedef enum json_flags
{
    JSON_FLAG_ISO_STRICT = 0,
    JSON_FLAG_ALLOW_COMMENTS = 1u << 0,            // // line and /* block */ comments
    JSON_FLAG_ALLOW_TRAILING_COMMAS = 1u << 1,     // [1,] and {"a":1,}
    JSON_FLAG_ALLOW_NAN_INFINITY = 1u << 2,        // [+-]?NaN/Infinity literals (case-insensitive) and overflow
    JSON_FLAG_DUPLICATE_KEYS_FIRST = 1u << 3,      // keep first value on duplicate key
    JSON_FLAG_DUPLICATE_KEYS_LAST = 1u << 4,       // keep last value on duplicate key
    JSON_FLAG_IGNORE_TRAILING_DATA = 1u << 5,      // ignore anything after the root value
} json_flags;

typedef enum json_write_flags
{
    JSON_WRITE_FLAG_NONE = 0,
    JSON_WRITE_FLAG_ISO_STRICT = 1u << 0,          // reject non-finite NaN/Infinity literals
} json_write_flags;

typedef struct json_error
{
    int code;        // json_error_code
    size_t offset;   // byte offset into the input
    unsigned line;   // 1-based
    unsigned column; // 1-based byte column
} json_error;

typedef struct json_allocator
{
    void *user;
    void *(*alloc)(void *user, size_t size, size_t alignment);
    void (*free)(void *user, void *ptr, size_t size);
} json_allocator;

typedef struct json_string
{
    const char *data;
    size_t len;
} json_string;

typedef struct json_value json_value;
typedef struct json_document json_document;

typedef int (*json_write_fn)(void *user, const char *data, size_t len);

// Lifetime. flags is a bitwise OR of json_flags; 0 selects strict parsing.
JSON_API int json_document_init(json_document *doc, const json_allocator *allocator,
                                unsigned flags);
JSON_API void json_document_destroy(json_document *doc);
JSON_API int json_parse(json_document *doc, const void *data, size_t len,
                        json_error *error);
JSON_API const json_value *json_document_root(const json_document *doc);
JSON_API json_value *json_document_root_mut(json_document *doc);
JSON_API int json_document_set_root(json_document *doc, json_value *root);

// Inspection
JSON_API json_type json_value_type(const json_value *value);
JSON_API size_t json_array_count(const json_value *array);
JSON_API const json_value *json_array_get(const json_value *array, size_t index);
JSON_API size_t json_object_count(const json_value *object);
JSON_API const json_value *json_object_get(const json_value *object, const char *key, size_t key_len);
JSON_API const json_value *json_object_get_index(const json_value *object, size_t index,
                                                 json_string *out_key);

JSON_API int json_get_bool(const json_value *value, int *out);
JSON_API int json_get_string(const json_value *value, const char **data, size_t *len);
JSON_API int json_get_i64(const json_value *value, int64_t *out);
JSON_API int json_get_u64(const json_value *value, uint64_t *out);
JSON_API int json_get_double(const json_value *value, double *out);

// Construction / mutation (all memory comes from doc)
JSON_API json_value *json_new_null(json_document *doc);
JSON_API json_value *json_new_bool(json_document *doc, int value);
JSON_API json_value *json_new_int(json_document *doc, int64_t value);
JSON_API json_value *json_new_uint(json_document *doc, uint64_t value);
JSON_API json_value *json_new_double(json_document *doc, double value);
JSON_API json_value *json_new_string(json_document *doc, const char *data, size_t len);
JSON_API json_value *json_new_array(json_document *doc);
JSON_API json_value *json_new_object(json_document *doc);
JSON_API int json_array_push(json_document *doc, json_value *array, json_value *item);
JSON_API int json_object_set(json_document *doc, json_value *object,
                             const char *key, size_t key_len, json_value *value);

// Writer. indent <= 0 writes compact JSON; indent > 0 pretty-prints with that
// many spaces per level. flags is a bitwise OR of json_write_flags; with
// JSON_WRITE_FLAG_ISO_STRICT, NaN/Infinity literals make the write fail.
// Returns 1 on success, 0 if the callback returns 0 or a value is rejected.
JSON_API int json_write(const json_value *value, json_write_fn write_fn, void *user,
                        int indent, unsigned flags);

JSON_API const char *json_error_string(int code);

#endif // JSON_H

#if defined(JSON_IMPLEMENTATION) && !defined(JSON_IMPLEMENTATION_DONE)
#define JSON_IMPLEMENTATION_DONE

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>

#ifndef JSON_CHUNK_DEFAULT_SIZE
#define JSON_CHUNK_DEFAULT_SIZE 16384
#endif

typedef struct json_chunk
{
    struct json_chunk *prev;
    size_t size;
} json_chunk;

struct json_value
{
    json_type type;
    union
    {
        int boolean;
        struct
        {
            double d;
            int64_t i64;
            uint64_t u64;
            const char *raw;
            size_t raw_len;
            int is_integer;
            int is_negative;
        } number;
        json_string string;
        struct
        {
            json_value **items;
            size_t count;
            size_t cap;
        } array;
        struct
        {
            struct json_member *items;
            size_t count;
            size_t cap;
        } object;
    } as;
};

typedef struct json_member
{
    json_string key;
    json_value *value;
} json_member;

struct json_document
{
    json_allocator alloc;
    unsigned flags;
    json_chunk *chunks;
    unsigned char *cur;
    size_t cur_cap;
    size_t cur_used;
    json_value *root;
};

typedef struct json_parser
{
    json_document *doc;
    const unsigned char *data;
    size_t len;
    size_t pos;
    int depth;
    int error;
    size_t error_offset;
} json_parser;

//
// Allocator helpers
//

#ifndef JSON_NO_DEFAULT_ALLOCATOR
static void *
json_default_alloc(void *user, size_t size, size_t alignment)
{
    (void)user;
    (void)alignment;
    return malloc(size);
}

static void
json_default_free(void *user, void *ptr, size_t size)
{
    (void)user;
    (void)size;
    free(ptr);
}
#endif

static void *
json_doc_alloc(json_document *doc, size_t size, size_t alignment)
{
    if(size == 0) size = 1;
    if(alignment == 0) alignment = 8;
    if(alignment > 8) alignment = 8;

    size_t used = (doc->cur_used + (alignment - 1)) & ~(alignment - 1);
    if(!doc->cur || used > doc->cur_cap || size > doc->cur_cap - used)
    {
        size_t chunk_size = JSON_CHUNK_DEFAULT_SIZE;
        if(size + alignment + sizeof(json_chunk) > chunk_size)
        {
            chunk_size = size + alignment + sizeof(json_chunk);
        }

        size_t alloc_size = chunk_size;
        if(alloc_size > (size_t)-1 - sizeof(json_chunk)) return NULL;
        alloc_size += sizeof(json_chunk);

        json_chunk *chunk = (json_chunk *)doc->alloc.alloc(doc->alloc.user, alloc_size, 8);
        if(!chunk) return NULL;
        chunk->prev = doc->chunks;
        chunk->size = alloc_size;
        doc->chunks = chunk;

        doc->cur = (unsigned char *)(chunk + 1);
        doc->cur_cap = alloc_size - sizeof(json_chunk);
        doc->cur_used = 0;
        used = 0;
    }

    void *result = doc->cur + used;
    doc->cur_used = used + size;
    memset(result, 0, size);
    return result;
}

typedef struct json_doc_mark
{
    json_chunk *chunks;
    unsigned char *cur;
    size_t cur_cap;
    size_t cur_used;
} json_doc_mark;

static json_doc_mark
json_doc_mark_save(json_document *doc)
{
    json_doc_mark mark;
    mark.chunks = doc->chunks;
    mark.cur = doc->cur;
    mark.cur_cap = doc->cur_cap;
    mark.cur_used = doc->cur_used;
    return mark;
}

static void
json_doc_rollback(json_document *doc, json_doc_mark mark)
{
    if(doc->chunks != mark.chunks)
    {
        json_chunk *chunk = doc->chunks;
        while(chunk && chunk != mark.chunks)
        {
            json_chunk *prev = chunk->prev;
            if(doc->alloc.free) doc->alloc.free(doc->alloc.user, chunk, chunk->size);
            chunk = prev;
        }
        doc->chunks = mark.chunks;
    }
    doc->cur = mark.cur;
    doc->cur_cap = mark.cur_cap;
    doc->cur_used = mark.cur_used;
}

static char *
json_doc_strdup(json_document *doc, const char *data, size_t len)
{
    char *copy = (char *)json_doc_alloc(doc, len + 1, 1);
    if(!copy) return NULL;
    if(len) memcpy(copy, data, len);
    copy[len] = '\0';
    return copy;
}

//
// Public lifetime
//

JSON_API int
json_document_init(json_document *doc, const json_allocator *allocator, unsigned flags)
{
    if(!doc) return 0;

    unsigned known_flags = (unsigned)(JSON_FLAG_ALLOW_COMMENTS |
                                      JSON_FLAG_ALLOW_TRAILING_COMMAS |
                                      JSON_FLAG_ALLOW_NAN_INFINITY |
                                      JSON_FLAG_DUPLICATE_KEYS_FIRST |
                                      JSON_FLAG_DUPLICATE_KEYS_LAST |
                                      JSON_FLAG_IGNORE_TRAILING_DATA);
    unsigned unknown_flags = flags & ~known_flags;
    if(unknown_flags != 0) return 0;

    unsigned duplicate_modes = flags & (unsigned)(JSON_FLAG_DUPLICATE_KEYS_FIRST |
                                                  JSON_FLAG_DUPLICATE_KEYS_LAST);
    int conflicting_duplicate_modes =
        duplicate_modes == (unsigned)(JSON_FLAG_DUPLICATE_KEYS_FIRST |
                                      JSON_FLAG_DUPLICATE_KEYS_LAST);
    if(conflicting_duplicate_modes) return 0;

    memset(doc, 0, sizeof(*doc));

    if(allocator)
    {
        doc->alloc = *allocator;
        if(!doc->alloc.alloc)
        {
            memset(doc, 0, sizeof(*doc));
            return 0;
        }
    }
    else
    {
#ifdef JSON_NO_DEFAULT_ALLOCATOR
        return 0;
#else
        doc->alloc.user = NULL;
        doc->alloc.alloc = json_default_alloc;
        doc->alloc.free = json_default_free;
#endif
    }

    doc->flags = flags;
    return 1;
}

JSON_API void
json_document_destroy(json_document *doc)
{
    if(!doc) return;
    json_chunk *chunk = doc->chunks;
    while(chunk)
    {
        json_chunk *prev = chunk->prev;
        size_t size = chunk->size;
        if(doc->alloc.free) doc->alloc.free(doc->alloc.user, chunk, size);
        chunk = prev;
    }
    memset(doc, 0, sizeof(*doc));
}

static json_value *
json_alloc_value(json_document *doc, json_type type)
{
    json_value *value = (json_value *)json_doc_alloc(doc, sizeof(json_value), 8);
    if(!value) return NULL;
    value->type = type;
    return value;
}

//
// Public inspection
//

JSON_API json_type
json_value_type(const json_value *value)
{
    return value ? value->type : JSON_TYPE_NONE;
}

JSON_API size_t
json_array_count(const json_value *array)
{
    if(!array || array->type != JSON_TYPE_ARRAY) return 0;
    return array->as.array.count;
}

JSON_API const json_value *
json_array_get(const json_value *array, size_t index)
{
    if(!array || array->type != JSON_TYPE_ARRAY || index >= array->as.array.count) return NULL;
    return array->as.array.items[index];
}

JSON_API size_t
json_object_count(const json_value *object)
{
    if(!object || object->type != JSON_TYPE_OBJECT) return 0;
    return object->as.object.count;
}

JSON_API const json_value *
json_object_get(const json_value *object, const char *key, size_t key_len)
{
    if(!object || object->type != JSON_TYPE_OBJECT || !key) return NULL;
    json_member *members = object->as.object.items;
    for(size_t i = 0; i < object->as.object.count; i += 1)
    {
        if(members[i].key.len == key_len &&
           (key_len == 0 || memcmp(members[i].key.data, key, key_len) == 0))
        {
            return members[i].value;
        }
    }
    return NULL;
}

JSON_API const json_value *
json_object_get_index(const json_value *object, size_t index, json_string *out_key)
{
    if(!object || object->type != JSON_TYPE_OBJECT || index >= object->as.object.count) return NULL;
    json_member *member = &object->as.object.items[index];
    if(out_key) *out_key = member->key;
    return member->value;
}

JSON_API int
json_get_bool(const json_value *value, int *out)
{
    if(!value || value->type != JSON_TYPE_BOOL) return 0;
    if(out) *out = value->as.boolean;
    return 1;
}

JSON_API int
json_get_string(const json_value *value, const char **data, size_t *len)
{
    if(!value || value->type != JSON_TYPE_STRING) return 0;
    if(data) *data = value->as.string.data;
    if(len) *len = value->as.string.len;
    return 1;
}

JSON_API int
json_get_i64(const json_value *value, int64_t *out)
{
    if(!value || value->type != JSON_TYPE_NUMBER || !value->as.number.is_integer) return 0;
    if(value->as.number.is_negative)
    {
        if(out) *out = value->as.number.i64;
        return 1;
    }
    if(value->as.number.u64 > (uint64_t)INT64_MAX) return 0;
    if(out) *out = (int64_t)value->as.number.u64;
    return 1;
}

JSON_API int
json_get_u64(const json_value *value, uint64_t *out)
{
    if(!value || value->type != JSON_TYPE_NUMBER || !value->as.number.is_integer) return 0;
    if(value->as.number.is_negative) return 0;
    if(out) *out = value->as.number.u64;
    return 1;
}

JSON_API int
json_get_double(const json_value *value, double *out)
{
    if(!value || value->type != JSON_TYPE_NUMBER) return 0;
    if(out) *out = value->as.number.d;
    return 1;
}

//
// Public construction / mutation
//

JSON_API json_value *
json_new_null(json_document *doc)
{
    if(!doc) return NULL;
    return json_alloc_value(doc, JSON_TYPE_NULL);
}

JSON_API json_value *
json_new_bool(json_document *doc, int value)
{
    if(!doc) return NULL;
    json_value *v = json_alloc_value(doc, JSON_TYPE_BOOL);
    if(v) v->as.boolean = value ? 1 : 0;
    return v;
}

JSON_API json_value *
json_new_int(json_document *doc, int64_t value)
{
    if(!doc) return NULL;
    json_value *v = json_alloc_value(doc, JSON_TYPE_NUMBER);
    if(!v) return NULL;
    v->as.number.d = (double)value;
    v->as.number.is_integer = 1;
    v->as.number.is_negative = (value < 0);
    v->as.number.i64 = value;
    v->as.number.u64 = (value >= 0) ? (uint64_t)value : 0;
    return v;
}

JSON_API json_value *
json_new_uint(json_document *doc, uint64_t value)
{
    if(!doc) return NULL;
    json_value *v = json_alloc_value(doc, JSON_TYPE_NUMBER);
    if(!v) return NULL;
    v->as.number.d = (double)value;
    v->as.number.is_integer = 1;
    v->as.number.is_negative = 0;
    v->as.number.u64 = value;
    v->as.number.i64 = (value <= (uint64_t)INT64_MAX) ? (int64_t)value : 0;
    return v;
}

JSON_API json_value *
json_new_double(json_document *doc, double value)
{
    if(!doc) return NULL;
    if(!isfinite(value)) return NULL;
    json_value *v = json_alloc_value(doc, JSON_TYPE_NUMBER);
    if(!v) return NULL;
    v->as.number.d = value;
    v->as.number.is_integer = 0;
    v->as.number.is_negative = (value < 0.0);
    return v;
}

JSON_API json_value *
json_new_string(json_document *doc, const char *data, size_t len)
{
    if(!doc || (!data && len > 0)) return NULL;
    json_value *v = json_alloc_value(doc, JSON_TYPE_STRING);
    if(!v) return NULL;
    char *copy = json_doc_strdup(doc, data ? data : "", len);
    if(!copy) return NULL;
    v->as.string.data = copy;
    v->as.string.len = len;
    return v;
}

JSON_API json_value *
json_new_array(json_document *doc)
{
    if(!doc) return NULL;
    return json_alloc_value(doc, JSON_TYPE_ARRAY);
}

JSON_API json_value *
json_new_object(json_document *doc)
{
    if(!doc) return NULL;
    return json_alloc_value(doc, JSON_TYPE_OBJECT);
}

JSON_API int
json_array_push(json_document *doc, json_value *array, json_value *item)
{
    if(!doc || !array || array->type != JSON_TYPE_ARRAY || !item) return 0;
    if(array->as.array.count == array->as.array.cap)
    {
        size_t new_cap = array->as.array.cap ? array->as.array.cap * 2 : 4;
        if(new_cap < array->as.array.cap) return 0;
        if(new_cap > ((size_t)-1) / sizeof(json_value *)) return 0;
        json_value **new_items = (json_value **)json_doc_alloc(
            doc, new_cap * sizeof(json_value *), 8);
        if(!new_items) return 0;
        if(array->as.array.count)
        {
            memcpy(new_items, array->as.array.items,
                   array->as.array.count * sizeof(json_value *));
        }
        array->as.array.items = new_items;
        array->as.array.cap = new_cap;
    }
    array->as.array.items[array->as.array.count++] = item;
    return 1;
}

JSON_API int
json_object_set(json_document *doc, json_value *object,
                const char *key, size_t key_len, json_value *value)
{
    if(!doc || !object || object->type != JSON_TYPE_OBJECT || !key || !value) return 0;

    for(size_t i = 0; i < object->as.object.count; i += 1)
    {
        json_member *member = &object->as.object.items[i];
        if(member->key.len == key_len &&
           (key_len == 0 || memcmp(member->key.data, key, key_len) == 0))
        {
            member->value = value;
            return 1;
        }
    }

    if(object->as.object.count == object->as.object.cap)
    {
        size_t new_cap = object->as.object.cap ? object->as.object.cap * 2 : 4;
        if(new_cap < object->as.object.cap) return 0;
        if(new_cap > ((size_t)-1) / sizeof(json_member)) return 0;
        json_member *new_items = (json_member *)json_doc_alloc(
            doc, new_cap * sizeof(json_member), 8);
        if(!new_items) return 0;
        if(object->as.object.count)
        {
            memcpy(new_items, object->as.object.items,
                   object->as.object.count * sizeof(json_member));
        }
        object->as.object.items = new_items;
        object->as.object.cap = new_cap;
    }

    char *key_copy = json_doc_strdup(doc, key, key_len);
    if(!key_copy) return 0;
    json_member *member = &object->as.object.items[object->as.object.count++];
    member->key.data = key_copy;
    member->key.len = key_len;
    member->value = value;
    return 1;
}

//
// Parser
//

static void
json_parser_fail(json_parser *p, int code, size_t offset)
{
    if(p->error == JSON_OK)
    {
        p->error = code;
        p->error_offset = offset;
    }
}

static void
json_skip_ws(json_parser *p)
{
    unsigned flags = p->doc->flags;
    int allow_comments = (flags & JSON_FLAG_ALLOW_COMMENTS) != 0;

    while(p->pos < p->len)
    {
        unsigned char c = p->data[p->pos];
        if(c == ' ' || c == '\t' || c == '\n' || c == '\r')
        {
            p->pos += 1;
            continue;
        }
        if(!allow_comments || c != '/') break;

        if(p->pos + 1 >= p->len)
        {
            json_parser_fail(p, JSON_ERROR_COMMENT, p->pos);
            p->pos = p->len;
            return;
        }

        unsigned char next = p->data[p->pos + 1];
        if(next == '/')
        {
            p->pos += 2;
            while(p->pos < p->len &&
                  p->data[p->pos] != '\n' && p->data[p->pos] != '\r')
            {
                p->pos += 1;
            }
            continue;
        }
        if(next == '*')
        {
            size_t comment_start = p->pos;
            p->pos += 2;
            int closed = 0;
            while(p->pos + 1 < p->len)
            {
                if(p->data[p->pos] == '*' && p->data[p->pos + 1] == '/')
                {
                    p->pos += 2;
                    closed = 1;
                    break;
                }
                p->pos += 1;
            }
            if(!closed)
            {
                json_parser_fail(p, JSON_ERROR_COMMENT, comment_start);
                p->pos = p->len;
                return;
            }
            continue;
        }
        break;
    }
}

static int
json_hex_value(unsigned char c)
{
    if(c >= '0' && c <= '9') return (int)(c - '0');
    if(c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if(c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static int
json_is_continuation(unsigned char c)
{
    return (c & 0xC0) == 0x80;
}

// Returns 1 and the sequence length if data[pos..] is a valid UTF-8 scalar.
static int
json_utf8_stream_validate(const unsigned char *data, size_t len, size_t pos, size_t *out_len)
{
    unsigned char c = data[pos];
    size_t n = 0;
    uint32_t cp = 0;

    if(c < 0x80)
    {
        n = 1;
        cp = c;
    }
    else if((c & 0xE0) == 0xC0)
    {
        n = 2;
        if(pos + n > len) return 0;
        cp = (uint32_t)(c & 0x1F);
        if(!json_is_continuation(data[pos + 1])) return 0;
        cp = (cp << 6) | (uint32_t)(data[pos + 1] & 0x3F);
        if(cp < 0x80) return 0;
    }
    else if((c & 0xF0) == 0xE0)
    {
        n = 3;
        if(pos + n > len) return 0;
        if(!json_is_continuation(data[pos + 1]) || !json_is_continuation(data[pos + 2])) return 0;
        cp = (uint32_t)(c & 0x0F);
        cp = (cp << 6) | (uint32_t)(data[pos + 1] & 0x3F);
        cp = (cp << 6) | (uint32_t)(data[pos + 2] & 0x3F);
        if(cp < 0x800) return 0;
        if(cp >= 0xD800 && cp <= 0xDFFF) return 0;
    }
    else if((c & 0xF8) == 0xF0)
    {
        n = 4;
        if(pos + n > len) return 0;
        if(!json_is_continuation(data[pos + 1]) || !json_is_continuation(data[pos + 2]) ||
           !json_is_continuation(data[pos + 3])) return 0;
        cp = (uint32_t)(c & 0x07);
        cp = (cp << 6) | (uint32_t)(data[pos + 1] & 0x3F);
        cp = (cp << 6) | (uint32_t)(data[pos + 2] & 0x3F);
        cp = (cp << 6) | (uint32_t)(data[pos + 3] & 0x3F);
        if(cp < 0x10000 || cp > 0x10FFFF) return 0;
    }
    else
    {
        return 0;
    }

    if(out_len) *out_len = n;
    return 1;
}

static size_t
json_utf8_encode(uint32_t cp, unsigned char out[4])
{
    if(cp < 0x80)
    {
        out[0] = (unsigned char)cp;
        return 1;
    }
    if(cp < 0x800)
    {
        out[0] = (unsigned char)(0xC0 | (cp >> 6));
        out[1] = (unsigned char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if(cp < 0x10000)
    {
        out[0] = (unsigned char)(0xE0 | (cp >> 12));
        out[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (unsigned char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (unsigned char)(0xF0 | (cp >> 18));
    out[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (unsigned char)(0x80 | (cp & 0x3F));
    return 4;
}

static int
json_parse_hex4(const unsigned char *data, size_t len, size_t pos, uint32_t *out)
{
    if(pos + 4 > len) return 0;
    uint32_t value = 0;
    for(int i = 0; i < 4; i += 1)
    {
        int digit = json_hex_value(data[pos + (size_t)i]);
        if(digit < 0) return 0;
        value = (value << 4) | (uint32_t)digit;
    }
    *out = value;
    return 1;
}

// pos points at the backslash. Returns decoded byte count (0 on error) and
// advances *out_next to the first byte after the escape.
static size_t
json_decode_escape(const unsigned char *data, size_t len, size_t pos,
                   size_t *out_next, unsigned char out[4])
{
    if(pos + 1 >= len) return 0;
    unsigned char c = data[pos + 1];
    size_t next = pos + 2;
    uint32_t cp = 0;
    size_t out_len = 0;

    switch(c)
    {
        case '"': cp = '"'; out[0] = '"'; out_len = 1; break;
        case '\\': cp = '\\'; out[0] = '\\'; out_len = 1; break;
        case '/': cp = '/'; out[0] = '/'; out_len = 1; break;
        case 'b': cp = '\b'; out[0] = '\b'; out_len = 1; break;
        case 'f': cp = '\f'; out[0] = '\f'; out_len = 1; break;
        case 'n': cp = '\n'; out[0] = '\n'; out_len = 1; break;
        case 'r': cp = '\r'; out[0] = '\r'; out_len = 1; break;
        case 't': cp = '\t'; out[0] = '\t'; out_len = 1; break;
        case 'u':
        {
            if(!json_parse_hex4(data, len, pos + 2, &cp)) return 0;
            next = pos + 6;
            if(cp >= 0xD800 && cp <= 0xDBFF)
            {
                uint32_t low = 0;
                if(next + 6 > len || data[next] != '\\' || data[next + 1] != 'u') return 0;
                if(!json_parse_hex4(data, len, next + 2, &low)) return 0;
                if(low < 0xDC00 || low > 0xDFFF) return 0;
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                next += 6;
            }
            else if(cp >= 0xDC00 && cp <= 0xDFFF)
            {
                return 0;
            }
            out_len = json_utf8_encode(cp, out);
            break;
        }
        default:
            return 0;
    }

    (void)cp;
    if(out_next) *out_next = next;
    return out_len;
}

// Current position must be at the opening quote. On success advances past the
// closing quote and returns 1.
static int
json_parse_string_raw(json_parser *p, json_string *out)
{
    if(p->pos >= p->len || p->data[p->pos] != '"')
    {
        json_parser_fail(p, JSON_ERROR_UNEXPECTED_CHAR, p->pos);
        return 0;
    }
    p->pos += 1;
    size_t start = p->pos;
    size_t scan = start;
    size_t decoded_len = 0;
    int closed = 0;

    while(scan < p->len)
    {
        unsigned char c = p->data[scan];
        if(c == '"')
        {
            closed = 1;
            break;
        }
        if(c == '\\')
        {
            unsigned char tmp[4];
            size_t next = 0;
            size_t n = json_decode_escape(p->data, p->len, scan, &next, tmp);
            if(n == 0)
            {
                json_parser_fail(p, JSON_ERROR_STRING_ESCAPE, scan);
                return 0;
            }
            decoded_len += n;
            scan = next;
            continue;
        }
        if(c < 0x20)
        {
            json_parser_fail(p, JSON_ERROR_STRING_CONTROL, scan);
            return 0;
        }
        if(c < 0x80)
        {
            decoded_len += 1;
            scan += 1;
            continue;
        }
        size_t seq_len = 0;
        if(!json_utf8_stream_validate(p->data, p->len, scan, &seq_len))
        {
            json_parser_fail(p, JSON_ERROR_STRING_UTF8, scan);
            return 0;
        }
        decoded_len += seq_len;
        scan += seq_len;
    }

    if(!closed)
    {
        json_parser_fail(p, JSON_ERROR_UNEXPECTED_END, p->len);
        return 0;
    }

    char *buffer = (char *)json_doc_alloc(p->doc, decoded_len + 1, 1);
    if(!buffer)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, scan);
        return 0;
    }

    size_t write = 0;
    size_t at = start;
    while(at < scan)
    {
        unsigned char c = p->data[at];
        if(c == '\\')
        {
            unsigned char tmp[4];
            size_t next = 0;
            size_t n = json_decode_escape(p->data, p->len, at, &next, tmp);
            if(n == 0)
            {
                json_parser_fail(p, JSON_ERROR_STRING_ESCAPE, at);
                return 0;
            }
            memcpy(buffer + write, tmp, n);
            write += n;
            at = next;
            continue;
        }
        if(c < 0x80)
        {
            buffer[write++] = (char)c;
            at += 1;
            continue;
        }
        size_t seq_len = 0;
        if(!json_utf8_stream_validate(p->data, p->len, at, &seq_len))
        {
            json_parser_fail(p, JSON_ERROR_STRING_UTF8, at);
            return 0;
        }
        memcpy(buffer + write, p->data + at, seq_len);
        write += seq_len;
        at += seq_len;
    }
    buffer[write] = '\0';

    out->data = buffer;
    out->len = write;
    p->pos = scan + 1;
    return 1;
}

static json_value *
json_parse_value(json_parser *p);

static int
json_is_value_terminator(json_parser *p, unsigned char c)
{
    if(c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
       c == ',' || c == ']' || c == '}')
    {
        return 1;
    }
    unsigned flags = p->doc->flags;
    int comments_end_token = (flags & JSON_FLAG_ALLOW_COMMENTS) && c == '/';
    int trailing_data_ignored = (flags & JSON_FLAG_IGNORE_TRAILING_DATA) != 0;
    return comments_end_token || trailing_data_ignored;
}

static int
json_match_word_ci(const unsigned char *data, size_t len, size_t pos, const char *word)
{
    size_t word_len = strlen(word);
    if(pos + word_len > len) return 0;
    for(size_t i = 0; i < word_len; i += 1)
    {
        unsigned char c = data[pos + i];
        if(c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        if(c != (unsigned char)word[i]) return 0;
    }
    return 1;
}

static json_value *
json_parse_special_number(json_parser *p, size_t end, double d, int negative)
{
    size_t start = p->pos;
    if(end < p->len && !json_is_value_terminator(p, p->data[end]))
    {
        json_parser_fail(p, JSON_ERROR_NUMBER, start);
        return NULL;
    }

    size_t literal_len = end - start;
    char *raw = (char *)json_doc_alloc(p->doc, literal_len + 1, 1);
    if(!raw)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, start);
        return NULL;
    }
    memcpy(raw, p->data + start, literal_len);
    raw[literal_len] = '\0';

    json_value *value = json_alloc_value(p->doc, JSON_TYPE_NUMBER);
    if(!value)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, start);
        return NULL;
    }
    value->as.number.d = d;
    value->as.number.raw = raw;
    value->as.number.raw_len = literal_len;
    value->as.number.is_integer = 0;
    value->as.number.is_negative = negative;
    p->pos = end;
    return value;
}

static json_value *
json_parse_number(json_parser *p)
{
    size_t start = p->pos;
    size_t at = start;
    int negative = 0;
    int has_frac = 0;
    int has_exp = 0;

    if(at < p->len && p->data[at] == '-')
    {
        negative = 1;
        at += 1;
    }

    if(at >= p->len)
    {
        json_parser_fail(p, JSON_ERROR_NUMBER, start);
        return NULL;
    }

    if(p->data[at] == '0')
    {
        at += 1;
        if(at < p->len && p->data[at] >= '0' && p->data[at] <= '9')
        {
            json_parser_fail(p, JSON_ERROR_NUMBER, start);
            return NULL;
        }
    }
    else if(p->data[at] >= '1' && p->data[at] <= '9')
    {
        at += 1;
        while(at < p->len && p->data[at] >= '0' && p->data[at] <= '9') at += 1;
    }
    else
    {
        json_parser_fail(p, JSON_ERROR_NUMBER, start);
        return NULL;
    }

    if(at < p->len && p->data[at] == '.')
    {
        has_frac = 1;
        at += 1;
        if(at >= p->len || p->data[at] < '0' || p->data[at] > '9')
        {
            json_parser_fail(p, JSON_ERROR_NUMBER, start);
            return NULL;
        }
        while(at < p->len && p->data[at] >= '0' && p->data[at] <= '9') at += 1;
    }

    if(at < p->len && (p->data[at] == 'e' || p->data[at] == 'E'))
    {
        has_exp = 1;
        at += 1;
        if(at < p->len && (p->data[at] == '+' || p->data[at] == '-')) at += 1;
        if(at >= p->len || p->data[at] < '0' || p->data[at] > '9')
        {
            json_parser_fail(p, JSON_ERROR_NUMBER, start);
            return NULL;
        }
        while(at < p->len && p->data[at] >= '0' && p->data[at] <= '9') at += 1;
    }

    if(at < p->len)
    {
        int terminator = json_is_value_terminator(p, p->data[at]);
        if(!terminator)
        {
            json_parser_fail(p, JSON_ERROR_NUMBER, start);
            return NULL;
        }
    }

    size_t token_len = at - start;
    char *raw = (char *)json_doc_alloc(p->doc, token_len + 1, 1);
    if(!raw)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, start);
        return NULL;
    }
    memcpy(raw, p->data + start, token_len);
    raw[token_len] = '\0';

    char *end = NULL;
    double d = strtod(raw, &end);
    int allow_non_finite = (p->doc->flags & JSON_FLAG_ALLOW_NAN_INFINITY) != 0;
    int invalid_number = !end || (size_t)(end - raw) != token_len;
    int rejected_overflow = !allow_non_finite && !isfinite(d);
    if(invalid_number || rejected_overflow)
    {
        json_parser_fail(p, JSON_ERROR_NUMBER, start);
        return NULL;
    }

    json_value *value = json_alloc_value(p->doc, JSON_TYPE_NUMBER);
    if(!value)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, start);
        return NULL;
    }
    value->as.number.d = d;
    value->as.number.raw = raw;
    value->as.number.raw_len = token_len;
    value->as.number.is_negative = negative;

    if(!has_frac && !has_exp)
    {
        size_t digit_at = negative ? start + 1 : start;
        uint64_t magnitude = 0;
        int overflow = 0;
        for(size_t i = digit_at; i < at; i += 1)
        {
            unsigned digit = (unsigned)(p->data[i] - '0');
            if(magnitude > (UINT64_MAX - digit) / 10)
            {
                overflow = 1;
                break;
            }
            magnitude = magnitude * 10 + digit;
        }
        if(!overflow)
        {
            if(negative)
            {
                if(magnitude <= 9223372036854775808ULL)
                {
                    value->as.number.is_integer = 1;
                    if(magnitude == 9223372036854775808ULL)
                    {
                        value->as.number.i64 = INT64_MIN;
                    }
                    else
                    {
                        value->as.number.i64 = -(int64_t)magnitude;
                    }
                }
            }
            else
            {
                value->as.number.is_integer = 1;
                value->as.number.u64 = magnitude;
                if(magnitude <= (uint64_t)INT64_MAX)
                {
                    value->as.number.i64 = (int64_t)magnitude;
                }
            }
        }
    }

    p->pos = at;
    return value;
}

static json_value *
json_parse_array(json_parser *p)
{
    size_t start = p->pos;
    p->pos += 1; // '['
    if(p->depth >= JSON_MAX_DEPTH)
    {
        json_parser_fail(p, JSON_ERROR_DEPTH, start);
        return NULL;
    }
    p->depth += 1;

    json_value *array = json_alloc_value(p->doc, JSON_TYPE_ARRAY);
    if(!array)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, start);
        return NULL;
    }

    json_skip_ws(p);
    if(p->pos < p->len && p->data[p->pos] == ']')
    {
        p->pos += 1;
        p->depth -= 1;
        return array;
    }

    while(1)
    {
        json_skip_ws(p);
        int trailing_comma = (p->doc->flags & JSON_FLAG_ALLOW_TRAILING_COMMAS) != 0;
        int at_closing = p->pos < p->len && p->data[p->pos] == ']';
        if(trailing_comma && at_closing)
        {
            p->pos += 1;
            p->depth -= 1;
            return array;
        }
        json_value *item = json_parse_value(p);
        if(!item) return NULL;
        if(!json_array_push(p->doc, array, item))
        {
            json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
            return NULL;
        }

        json_skip_ws(p);
        if(p->pos >= p->len)
        {
            json_parser_fail(p, JSON_ERROR_UNEXPECTED_END, p->len);
            return NULL;
        }
        unsigned char c = p->data[p->pos];
        if(c == ',')
        {
            p->pos += 1;
            continue;
        }
        if(c == ']')
        {
            p->pos += 1;
            p->depth -= 1;
            return array;
        }
        json_parser_fail(p, JSON_ERROR_UNEXPECTED_CHAR, p->pos);
        return NULL;
    }
}

static json_value *
json_parse_object(json_parser *p)
{
    size_t start = p->pos;
    p->pos += 1; // '{'
    if(p->depth >= JSON_MAX_DEPTH)
    {
        json_parser_fail(p, JSON_ERROR_DEPTH, start);
        return NULL;
    }
    p->depth += 1;

    json_value *object = json_alloc_value(p->doc, JSON_TYPE_OBJECT);
    if(!object)
    {
        json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, start);
        return NULL;
    }

    json_skip_ws(p);
    if(p->pos < p->len && p->data[p->pos] == '}')
    {
        p->pos += 1;
        p->depth -= 1;
        return object;
    }

    while(1)
    {
        json_skip_ws(p);
        unsigned flags = p->doc->flags;
        int trailing_comma = (flags & JSON_FLAG_ALLOW_TRAILING_COMMAS) != 0;
        int at_closing = p->pos < p->len && p->data[p->pos] == '}';
        if(trailing_comma && at_closing)
        {
            p->pos += 1;
            p->depth -= 1;
            return object;
        }

        json_doc_mark value_mark = json_doc_mark_save(p->doc);
        size_t key_offset = p->pos;
        json_string key = {0};
        if(!json_parse_string_raw(p, &key)) return NULL;

        size_t existing_index = (size_t)-1;
        for(size_t i = 0; i < object->as.object.count; i += 1)
        {
            json_member *existing = &object->as.object.items[i];
            int same = (existing->key.len == key.len) &&
                       (key.len == 0 || memcmp(existing->key.data, key.data, key.len) == 0);
            if(same)
            {
                existing_index = i;
                break;
            }
        }

        int keep_first_duplicate = (flags & JSON_FLAG_DUPLICATE_KEYS_FIRST) != 0;
        int keep_last_duplicate = (flags & JSON_FLAG_DUPLICATE_KEYS_LAST) != 0;
        int duplicate_allowed = keep_first_duplicate || keep_last_duplicate;
        int duplicate_found = existing_index != (size_t)-1;
        if(duplicate_found && !duplicate_allowed)
        {
            json_parser_fail(p, JSON_ERROR_DUPLICATE_KEY, key_offset);
            return NULL;
        }

        json_skip_ws(p);
        if(p->pos >= p->len || p->data[p->pos] != ':')
        {
            json_parser_fail(p, JSON_ERROR_UNEXPECTED_CHAR, p->pos);
            return NULL;
        }
        p->pos += 1;

        json_skip_ws(p);
        json_value *value = json_parse_value(p);
        if(!value) return NULL;

        if(duplicate_found)
        {
            if(keep_first_duplicate)
            {
                // Key and value were fully parsed/validated; drop their
                // allocations instead of keeping unreachable nodes.
                json_doc_rollback(p->doc, value_mark);
            }
            else if(keep_last_duplicate)
            {
                object->as.object.items[existing_index].value = value;
            }
        }
        else
        {
            if(object->as.object.count == object->as.object.cap)
            {
                size_t new_cap = object->as.object.cap ? object->as.object.cap * 2 : 4;
                if(new_cap < object->as.object.cap || new_cap > ((size_t)-1) / sizeof(json_member))
                {
                    json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
                    return NULL;
                }
                json_member *new_items = (json_member *)json_doc_alloc(
                    p->doc, new_cap * sizeof(json_member), 8);
                if(!new_items)
                {
                    json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
                    return NULL;
                }
                if(object->as.object.count)
                {
                    memcpy(new_items, object->as.object.items,
                           object->as.object.count * sizeof(json_member));
                }
                object->as.object.items = new_items;
                object->as.object.cap = new_cap;
            }

            json_member *member = &object->as.object.items[object->as.object.count++];
            member->key = key;
            member->value = value;
        }

        json_skip_ws(p);
        if(p->pos >= p->len)
        {
            json_parser_fail(p, JSON_ERROR_UNEXPECTED_END, p->len);
            return NULL;
        }
        unsigned char c = p->data[p->pos];
        if(c == ',')
        {
            p->pos += 1;
            continue;
        }
        if(c == '}')
        {
            p->pos += 1;
            p->depth -= 1;
            return object;
        }
        json_parser_fail(p, JSON_ERROR_UNEXPECTED_CHAR, p->pos);
        return NULL;
    }
}

static json_value *
json_parse_value(json_parser *p)
{
    json_skip_ws(p);
    if(p->pos >= p->len)
    {
        json_parser_fail(p, JSON_ERROR_UNEXPECTED_END, p->len);
        return NULL;
    }

    unsigned char c = p->data[p->pos];
    if(c == '{') return json_parse_object(p);
    if(c == '[') return json_parse_array(p);
    if(c == '"')
    {
        json_string str = {0};
        if(!json_parse_string_raw(p, &str)) return NULL;
        json_value *v = json_alloc_value(p->doc, JSON_TYPE_STRING);
        if(!v)
        {
            json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
            return NULL;
        }
        v->as.string = str;
        return v;
    }
    int allow_special_numbers = (p->doc->flags & JSON_FLAG_ALLOW_NAN_INFINITY) != 0;
    if(allow_special_numbers)
    {
        size_t word_pos = p->pos;
        int negative = 0;
        if(word_pos < p->len && (p->data[word_pos] == '+' || p->data[word_pos] == '-'))
        {
            negative = p->data[word_pos] == '-';
            word_pos += 1;
        }
        if(json_match_word_ci(p->data, p->len, word_pos, "nan"))
        {
            double d = negative ? -(double)NAN : (double)NAN;
            return json_parse_special_number(p, word_pos + 3, d, negative);
        }
        if(json_match_word_ci(p->data, p->len, word_pos, "infinity"))
        {
            double d = negative ? -(double)INFINITY : (double)INFINITY;
            return json_parse_special_number(p, word_pos + 8, d, negative);
        }
    }

    if(c == '-' || (c >= '0' && c <= '9')) return json_parse_number(p);

    if(p->pos + 4 <= p->len && memcmp(p->data + p->pos, "true", 4) == 0)
    {
        p->pos += 4;
        json_value *v = json_alloc_value(p->doc, JSON_TYPE_BOOL);
        if(!v)
        {
            json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
            return NULL;
        }
        v->as.boolean = 1;
        return v;
    }
    if(p->pos + 5 <= p->len && memcmp(p->data + p->pos, "false", 5) == 0)
    {
        p->pos += 5;
        json_value *v = json_alloc_value(p->doc, JSON_TYPE_BOOL);
        if(!v)
        {
            json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
            return NULL;
        }
        v->as.boolean = 0;
        return v;
    }
    if(p->pos + 4 <= p->len && memcmp(p->data + p->pos, "null", 4) == 0)
    {
        p->pos += 4;
        json_value *v = json_alloc_value(p->doc, JSON_TYPE_NULL);
        if(!v)
        {
            json_parser_fail(p, JSON_ERROR_OUT_OF_MEMORY, p->pos);
            return NULL;
        }
        return v;
    }

    json_parser_fail(p, JSON_ERROR_UNEXPECTED_CHAR, p->pos);
    return NULL;
}

static void
json_error_locate(const unsigned char *data, size_t len, size_t offset,
                  unsigned *out_line, unsigned *out_column)
{
    unsigned line = 1;
    unsigned column = 1;
    if(offset > len) offset = len;
    for(size_t i = 0; i < offset; i += 1)
    {
        if(data[i] == '\n')
        {
            line += 1;
            column = 1;
        }
        else
        {
            column += 1;
        }
    }
    *out_line = line;
    *out_column = column;
}

JSON_API int
json_parse(json_document *doc, const void *data, size_t len, json_error *error)
{
    if(error) memset(error, 0, sizeof(*error));
    if(!doc || !doc->alloc.alloc || (!data && len > 0))
    {
        if(error) error->code = JSON_ERROR_INVALID_ARGUMENT;
        return 0;
    }

    json_parser p = {0};
    p.doc = doc;
    p.data = (const unsigned char *)data;
    p.len = len;
    p.pos = 0;

    if(p.len >= 3 && p.data[0] == 0xEF && p.data[1] == 0xBB && p.data[2] == 0xBF)
    {
        p.pos = 3;
    }

    json_value *root = json_parse_value(&p);
    if(root)
    {
        int ignore_trailing = (doc->flags & JSON_FLAG_IGNORE_TRAILING_DATA) != 0;
        if(!ignore_trailing)
        {
            json_skip_ws(&p);
            if(p.error != JSON_OK)
            {
                root = NULL;
            }
            else if(p.pos != p.len)
            {
                json_parser_fail(&p, JSON_ERROR_TRAILING_DATA, p.pos);
                root = NULL;
            }
        }
    }

    if(!root)
    {
        if(error)
        {
            error->code = p.error ? p.error : JSON_ERROR_UNEXPECTED_CHAR;
            error->offset = p.error_offset;
            json_error_locate(p.data, p.len, p.error_offset, &error->line, &error->column);
        }
        json_document_destroy(doc);
        return 0;
    }

    doc->root = root;
    return 1;
}

JSON_API const json_value *
json_document_root(const json_document *doc)
{
    return doc ? doc->root : NULL;
}

JSON_API json_value *
json_document_root_mut(json_document *doc)
{
    return doc ? doc->root : NULL;
}

JSON_API int
json_document_set_root(json_document *doc, json_value *root)
{
    if(!doc) return 0;
    doc->root = root;
    return 1;
}

//
// Writer
//

typedef struct json_writer
{
    json_write_fn write_fn;
    void *user;
    int indent;
    int depth;
    int failed;
    unsigned flags;
} json_writer;

static void
json_writer_emit(json_writer *w, const char *data, size_t len)
{
    if(w->failed || len == 0) return;
    if(!w->write_fn(w->user, data, len)) w->failed = 1;
}

static void
json_writer_char(json_writer *w, char c)
{
    json_writer_emit(w, &c, 1);
}

static void
json_writer_indent(json_writer *w, int depth)
{
    json_writer_char(w, '\n');
    for(int i = 0; i < depth * w->indent; i += 1)
    {
        json_writer_char(w, ' ');
    }
}

static void
json_writer_hex4(json_writer *w, unsigned value)
{
    static const char hex[] = "0123456789abcdef";
    char buf[6];
    buf[0] = '\\';
    buf[1] = 'u';
    buf[2] = '0';
    buf[3] = '0';
    buf[4] = hex[(value >> 4) & 0xF];
    buf[5] = hex[value & 0xF];
    json_writer_emit(w, buf, 6);
}

static void
json_writer_string(json_writer *w, json_string str)
{
    json_writer_char(w, '"');
    for(size_t i = 0; i < str.len; i += 1)
    {
        unsigned char c = (unsigned char)str.data[i];
        switch(c)
        {
            case '"': json_writer_emit(w, "\\\"", 2); break;
            case '\\': json_writer_emit(w, "\\\\", 2); break;
            case '\b': json_writer_emit(w, "\\b", 2); break;
            case '\f': json_writer_emit(w, "\\f", 2); break;
            case '\n': json_writer_emit(w, "\\n", 2); break;
            case '\r': json_writer_emit(w, "\\r", 2); break;
            case '\t': json_writer_emit(w, "\\t", 2); break;
            default:
            {
                if(c < 0x20)
                {
                    json_writer_hex4(w, (unsigned)c);
                }
                else
                {
                    json_writer_char(w, (char)c);
                }
            } break;
        }
    }
    json_writer_char(w, '"');
}

static void
json_writer_u64(json_writer *w, uint64_t value)
{
    char buf[32];
    size_t at = sizeof(buf);
    do
    {
        buf[--at] = (char)('0' + (value % 10));
        value /= 10;
    } while(value != 0);
    json_writer_emit(w, buf + at, sizeof(buf) - at);
}

static void
json_writer_i64(json_writer *w, int64_t value)
{
    if(value < 0)
    {
        json_writer_char(w, '-');
        uint64_t magnitude = (uint64_t)(-(value + 1)) + 1;
        json_writer_u64(w, magnitude);
    }
    else
    {
        json_writer_u64(w, (uint64_t)value);
    }
}

static int
json_raw_looks_like_json_number(const char *raw, size_t len)
{
    if(!raw || len == 0) return 0;
    size_t at = 0;
    if(raw[at] == '-')
    {
        at += 1;
        if(at >= len) return 0;
    }
    return raw[at] >= '0' && raw[at] <= '9';
}

static void
json_writer_value(json_writer *w, const json_value *value)
{
    if(w->failed || !value)
    {
        w->failed = 1;
        return;
    }

    switch(value->type)
    {
        case JSON_TYPE_NULL:
        {
            json_writer_emit(w, "null", 4);
        } break;
        case JSON_TYPE_BOOL:
        {
            if(value->as.boolean) json_writer_emit(w, "true", 4);
            else json_writer_emit(w, "false", 5);
        } break;
        case JSON_TYPE_NUMBER:
        {
            int strict = (w->flags & JSON_WRITE_FLAG_ISO_STRICT) != 0;
            if(value->as.number.raw)
            {
                int raw_is_json_number =
                    json_raw_looks_like_json_number(value->as.number.raw,
                                                    value->as.number.raw_len);
                int reject_raw = strict && !raw_is_json_number;
                if(reject_raw) w->failed = 1;
                else json_writer_emit(w, value->as.number.raw, value->as.number.raw_len);
            }
            else if(value->as.number.is_integer)
            {
                if(value->as.number.is_negative) json_writer_i64(w, value->as.number.i64);
                else json_writer_u64(w, value->as.number.u64);
            }
            else
            {
                int reject_non_finite = strict && !isfinite(value->as.number.d);
                if(reject_non_finite) w->failed = 1;
                else
                {
                    char buf[64];
                    int n = snprintf(buf, sizeof(buf), "%.17g", value->as.number.d);
                    if(n <= 0 || (size_t)n >= sizeof(buf)) w->failed = 1;
                    else json_writer_emit(w, buf, (size_t)n);
                }
            }
        } break;
        case JSON_TYPE_STRING:
        {
            json_writer_string(w, value->as.string);
        } break;
        case JSON_TYPE_ARRAY:
        {
            size_t count = value->as.array.count;
            if(count == 0)
            {
                json_writer_emit(w, "[]", 2);
                break;
            }
            json_writer_char(w, '[');
            w->depth += 1;
            for(size_t i = 0; i < count; i += 1)
            {
                if(i > 0) json_writer_char(w, ',');
                if(w->indent > 0) json_writer_indent(w, w->depth);
                json_writer_value(w, value->as.array.items[i]);
            }
            w->depth -= 1;
            if(w->indent > 0) json_writer_indent(w, w->depth);
            json_writer_char(w, ']');
        } break;
        case JSON_TYPE_OBJECT:
        {
            size_t count = value->as.object.count;
            if(count == 0)
            {
                json_writer_emit(w, "{}", 2);
                break;
            }
            json_writer_char(w, '{');
            w->depth += 1;
            for(size_t i = 0; i < count; i += 1)
            {
                json_member *member = &value->as.object.items[i];
                if(i > 0) json_writer_char(w, ',');
                if(w->indent > 0) json_writer_indent(w, w->depth);
                json_writer_string(w, member->key);
                json_writer_char(w, ':');
                if(w->indent > 0) json_writer_char(w, ' ');
                json_writer_value(w, member->value);
            }
            w->depth -= 1;
            if(w->indent > 0) json_writer_indent(w, w->depth);
            json_writer_char(w, '}');
        } break;
        default:
        {
            w->failed = 1;
        } break;
    }
}

JSON_API int
json_write(const json_value *value, json_write_fn write_fn, void *user,
           int indent, unsigned flags)
{
    unsigned unknown_flags = flags & ~(unsigned)JSON_WRITE_FLAG_ISO_STRICT;
    if(!value || !write_fn || indent < 0 || unknown_flags != 0) return 0;
    json_writer w = {0};
    w.write_fn = write_fn;
    w.user = user;
    w.indent = indent;
    w.depth = 0;
    w.flags = flags;
    json_writer_value(&w, value);
    return w.failed ? 0 : 1;
}

JSON_API const char *
json_error_string(int code)
{
    switch(code)
    {
        case JSON_OK: return "ok";
        case JSON_ERROR_INVALID_ARGUMENT: return "invalid argument";
        case JSON_ERROR_OUT_OF_MEMORY: return "out of memory";
        case JSON_ERROR_UNEXPECTED_END: return "unexpected end of input";
        case JSON_ERROR_UNEXPECTED_CHAR: return "unexpected character";
        case JSON_ERROR_TRAILING_DATA: return "trailing data";
        case JSON_ERROR_DEPTH: return "maximum nesting depth exceeded";
        case JSON_ERROR_STRING_ESCAPE: return "invalid string escape";
        case JSON_ERROR_STRING_CONTROL: return "unescaped control character in string";
        case JSON_ERROR_STRING_UTF8: return "invalid UTF-8 in string";
        case JSON_ERROR_NUMBER: return "invalid number";
        case JSON_ERROR_DUPLICATE_KEY: return "duplicate object key";
        case JSON_ERROR_COMMENT: return "invalid comment";
        default: return "unknown error";
    }
}

#endif // JSON_IMPLEMENTATION
