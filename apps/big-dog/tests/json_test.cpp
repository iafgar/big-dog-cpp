#define JSON_IMPLEMENTATION
#include "../code/big-dog-fw/deps/json.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define Check(expr) \
    do { \
        g_checks += 1; \
        if(!(expr)) { \
            g_failures += 1; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        } \
    } while(false)

static int
Parse(const char *text, unsigned flags, json_document *doc, json_error *err)
{
    memset(doc, 0, sizeof(*doc));
    memset(err, 0, sizeof(*err));
    if(!json_document_init(doc, NULL, flags)) return 0;
    return json_parse(doc, text, strlen(text), err);
}

static double
NumberDouble(const json_document *doc, const char *key)
{
    const json_value *root = json_document_root(doc);
    const json_value *value = key ? json_object_get(root, key, strlen(key)) : root;
    double out = 0.0;
    if(!json_get_double(value, &out)) return 42.0;
    return out;
}

static void
TestStrictMode(void)
{
    json_document doc;
    json_error err;

    Check(Parse("{\"a\":1}", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(NumberDouble(&doc, "a") == 1.0);
    json_document_destroy(&doc);

    Check(!Parse("// comment\n1", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
    Check(!Parse("[1,]", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
    Check(!Parse("{\"a\":1,}", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
    Check(!Parse("NaN", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
    Check(!Parse("1e999", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_NUMBER);
    Check(!Parse("{\"a\":1,\"a\":2}", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_DUPLICATE_KEY);
    Check(!Parse("1 2", JSON_FLAG_ISO_STRICT, &doc, &err));
    Check(err.code == JSON_ERROR_TRAILING_DATA);
}

static void
TestComments(void)
{
    json_document doc;
    json_error err;
    unsigned flags = JSON_FLAG_ALLOW_COMMENTS;

    Check(Parse("// head\n{ /* a */ \"url\": \"http://x/*y*/\" // tail\n}",
                flags, &doc, &err));
    const char *data = NULL;
    size_t len = 0;
    const json_value *url = json_object_get(json_document_root(&doc), "url", 3);
    Check(json_get_string(url, &data, &len));
    Check(len == 13 && memcmp(data, "http://x/*y*/", 13) == 0);
    json_document_destroy(&doc);

    Check(Parse("[1/* c */,2// end\n]", flags, &doc, &err));
    json_document_destroy(&doc);

    Check(Parse("1// trailing line comment", flags, &doc, &err));
    Check(NumberDouble(&doc, NULL) == 1.0);
    json_document_destroy(&doc);

    Check(!Parse("1 /* unclosed", flags, &doc, &err));
    Check(err.code == JSON_ERROR_COMMENT);
}

static void
TestTrailingCommas(void)
{
    json_document doc;
    json_error err;
    unsigned flags = JSON_FLAG_ALLOW_TRAILING_COMMAS;

    Check(Parse("[1,2,3,]", flags, &doc, &err));
    Check(json_array_count(json_document_root(&doc)) == 3);
    json_document_destroy(&doc);

    Check(Parse("{\"a\":1,\"b\":2,}", flags, &doc, &err));
    Check(json_object_count(json_document_root(&doc)) == 2);
    json_document_destroy(&doc);

    Check(Parse("[1, /* c */ ]", flags | JSON_FLAG_ALLOW_COMMENTS, &doc, &err));
    Check(json_array_count(json_document_root(&doc)) == 1);
    json_document_destroy(&doc);

    Check(!Parse("[1,,]", flags, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
    Check(!Parse("{\"a\":1,,}", flags, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
    Check(!Parse("[,]", flags, &doc, &err));
    Check(err.code == JSON_ERROR_UNEXPECTED_CHAR);
}

static void
TestNanInfinity(void)
{
    json_document doc;
    json_error err;
    unsigned flags = JSON_FLAG_ALLOW_NAN_INFINITY;

    Check(Parse("[NaN,Infinity,-Infinity,+Infinity,nan,-INFINITY,1e999,-1e999]",
                flags, &doc, &err));
    const json_value *root = json_document_root(&doc);
    double d = 0.0;
    Check(json_get_double(json_array_get(root, 0), &d) && isnan(d));
    Check(json_get_double(json_array_get(root, 1), &d) && isinf(d) && d > 0.0);
    Check(json_get_double(json_array_get(root, 2), &d) && isinf(d) && d < 0.0);
    Check(json_get_double(json_array_get(root, 3), &d) && isinf(d) && d > 0.0);
    Check(json_get_double(json_array_get(root, 4), &d) && isnan(d));
    Check(json_get_double(json_array_get(root, 5), &d) && isinf(d) && d < 0.0);
    Check(json_get_double(json_array_get(root, 6), &d) && isinf(d) && d > 0.0);
    Check(json_get_double(json_array_get(root, 7), &d) && isinf(d) && d < 0.0);

    const json_value *nan = json_array_get(root, 0);
    int64_t i64 = 0;
    uint64_t u64 = 0;
    Check(!json_get_i64(nan, &i64));
    Check(!json_get_u64(nan, &u64));
    json_document_destroy(&doc);

    Check(!Parse("NaNx", flags, &doc, &err));
    Check(err.code == JSON_ERROR_NUMBER);
    Check(!Parse("-Infinityx", flags, &doc, &err));
    Check(err.code == JSON_ERROR_NUMBER);

    Check(Parse("+Infinity", flags, &doc, &err));
    Check(NumberDouble(&doc, NULL) > 0.0 && isinf(NumberDouble(&doc, NULL)));
    json_document_destroy(&doc);
}

static void
TestDuplicateKeys(void)
{
    json_document doc;
    json_error err;
    const char *text = "{\"a\":1,\"b\":2,\"a\":3}";

    Check(Parse(text, JSON_FLAG_DUPLICATE_KEYS_FIRST, &doc, &err));
    Check(json_object_count(json_document_root(&doc)) == 2);
    Check(NumberDouble(&doc, "a") == 1.0);
    Check(NumberDouble(&doc, "b") == 2.0);
    json_string key = {0};
    Check(json_object_get_index(json_document_root(&doc), 0, &key) != NULL);
    Check(key.len == 1 && key.data[0] == 'a');
    json_document_destroy(&doc);

    Check(Parse(text, JSON_FLAG_DUPLICATE_KEYS_LAST, &doc, &err));
    Check(json_object_count(json_document_root(&doc)) == 2);
    Check(NumberDouble(&doc, "a") == 3.0);
    Check(json_object_get_index(json_document_root(&doc), 0, &key) != NULL);
    Check(key.len == 1 && key.data[0] == 'a');
    json_document_destroy(&doc);

    Check(!json_document_init(&doc, NULL,
                              JSON_FLAG_DUPLICATE_KEYS_FIRST |
                              JSON_FLAG_DUPLICATE_KEYS_LAST));
    Check(!json_document_init(&doc, NULL, 1u << 20));
}

static void
TestIgnoreTrailingData(void)
{
    json_document doc;
    json_error err;
    unsigned flags = JSON_FLAG_IGNORE_TRAILING_DATA;

    Check(Parse("{\"a\":1} trailing garbage { ", flags, &doc, &err));
    Check(NumberDouble(&doc, "a") == 1.0);
    json_document_destroy(&doc);

    Check(Parse("123xyz", flags, &doc, &err));
    Check(NumberDouble(&doc, NULL) == 123.0);
    json_document_destroy(&doc);

    Check(Parse("NaNxyz", flags | JSON_FLAG_ALLOW_NAN_INFINITY, &doc, &err));
    Check(isnan(NumberDouble(&doc, NULL)));
    json_document_destroy(&doc);
}

static void
TestDuplicateFirstDropsLargeValue(void)
{
    char text[40000];
    int at = snprintf(text, sizeof(text), "{\"a\":1,\"a\":\"");
    Check(at > 0);
    while(at < (int)sizeof(text) - 10)
    {
        text[at++] = 'x';
    }
    text[at++] = '"';
    text[at++] = '}';
    text[at] = 0;

    json_document doc;
    json_error err;
    Check(Parse(text, JSON_FLAG_DUPLICATE_KEYS_FIRST, &doc, &err));
    Check(json_object_count(json_document_root(&doc)) == 1);
    Check(NumberDouble(&doc, "a") == 1.0);
    json_document_destroy(&doc);
}

typedef struct WriteBuffer
{
    char data[256];
    size_t len;
} WriteBuffer;

static int
WriteCollect(void *user, const char *data, size_t len)
{
    WriteBuffer *buffer = (WriteBuffer *)user;
    if(buffer->len + len > sizeof(buffer->data)) return 0;
    memcpy(buffer->data + buffer->len, data, len);
    buffer->len += len;
    return 1;
}

static void
TestWriterStrict(void)
{
    json_document doc;
    json_error err;
    WriteBuffer buffer;

    Check(Parse("[NaN,Infinity,1e999]", JSON_FLAG_ALLOW_NAN_INFINITY, &doc, &err));
    const json_value *root = json_document_root(&doc);

    memset(&buffer, 0, sizeof(buffer));
    Check(json_write(root, WriteCollect, &buffer, 0, JSON_WRITE_FLAG_NONE));
    Check(buffer.len == 20 && memcmp(buffer.data, "[NaN,Infinity,1e999]", 20) == 0);

    memset(&buffer, 0, sizeof(buffer));
    Check(!json_write(root, WriteCollect, &buffer, 0, JSON_WRITE_FLAG_ISO_STRICT));
    json_document_destroy(&doc);

    Check(Parse("1e999", JSON_FLAG_ALLOW_NAN_INFINITY, &doc, &err));
    root = json_document_root(&doc);
    memset(&buffer, 0, sizeof(buffer));
    Check(json_write(root, WriteCollect, &buffer, 0, JSON_WRITE_FLAG_ISO_STRICT));
    Check(buffer.len == 5 && memcmp(buffer.data, "1e999", 5) == 0);
    json_document_destroy(&doc);

    Check(Parse("[1,2]", JSON_FLAG_ISO_STRICT, &doc, &err));
    root = json_document_root(&doc);
    memset(&buffer, 0, sizeof(buffer));
    Check(json_write(root, WriteCollect, &buffer, 0, JSON_WRITE_FLAG_ISO_STRICT));
    Check(!json_write(root, WriteCollect, &buffer, 0, 1u << 10));
    json_document_destroy(&doc);
}

int
main(void)
{
    TestStrictMode();
    TestComments();
    TestTrailingCommas();
    TestNanInfinity();
    TestDuplicateKeys();
    TestIgnoreTrailingData();
    TestDuplicateFirstDropsLargeValue();
    TestWriterStrict();

    if(g_failures)
    {
        printf("%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("json_test: %d checks passed\n", g_checks);
    return 0;
}
