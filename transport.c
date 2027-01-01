#include <curl/curl.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
#include <dlfcn.h>
#include <pthread.h>

// Loading system curl pulls in hundreds of frameworks, even for local commands.
#define CURL_SYMBOLS(X) \
    X(global_init) X(easy_init) X(easy_setopt) X(easy_perform) X(easy_getinfo) \
    X(easy_cleanup) X(slist_append) X(slist_free_all)
#define DECLARE(name) static __typeof__(&curl_##name) api_##name;
CURL_SYMBOLS(DECLARE)
#undef DECLARE
#define CURL_API(name) api_##name

static int curl_ready;

static void init_curl(void) {
    void *lib = dlopen("/usr/lib/libcurl.4.dylib", RTLD_LOCAL | RTLD_LAZY);
    if (!lib) return;
#define LOAD(name) if (!(api_##name = dlsym(lib, "curl_" #name))) return;
    CURL_SYMBOLS(LOAD)
#undef LOAD
    curl_ready = CURL_API(global_init)(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

static int ready(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    return pthread_once(&once, init_curl) == 0 && curl_ready;
}
#else
#define CURL_API(name) curl_##name

static int ready(void) {
    // The process owns the curl runtime; request handles may run concurrently.
    static atomic_int state;
    int start = 0;
    if (atomic_compare_exchange_strong(&state, &start, 1)) {
        atomic_store(&state, curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK ? 2 : -1);
    }
    do { start = atomic_load(&state); } while (start == 1);
    return start == 2;
}
#endif

typedef struct {
    char *data;
    size_t len, capacity, limit;
} Buffer;

typedef struct {
    Buffer body, headers;
    int32_t status;
} Response;

static size_t collect(Buffer *buf, const char *data, size_t n) {
    if (n > buf->limit - buf->len) return 0;
    size_t end = buf->len + n;
    if (end > buf->capacity) {
        size_t capacity = buf->capacity ? buf->capacity : 4096;
        while (capacity < end) capacity *= 2;
        if (capacity > buf->limit) capacity = buf->limit;
        char *next = realloc(buf->data, capacity);
        if (!next) return 0;
        buf->data = next;
        buf->capacity = capacity;
    }
    if (n) memcpy(buf->data + buf->len, data, n);
    buf->len = end;
    return n;
}

static size_t body_cb(char *data, size_t size, size_t count, void *opaque) {
    return collect(&((Response *)opaque)->body, data, size * count);
}

static size_t header_cb(char *data, size_t size, size_t count, void *opaque) {
    Response *response = opaque;
    size_t n = size * count;
    if (n >= 5 && !memcmp(data, "HTTP/", 5)) {
        response->headers.len = 0;
        response->body.len = 0;
    }
    return collect(&response->headers, data, n);
}

static char *copy_string(const uint8_t *s, size_t n) {
    if (n == SIZE_MAX || (n && memchr(s, 0, n))) return NULL;
    char *p = malloc(n + 1);
    if (p) {
        if (n) memcpy(p, s, n);
        p[n] = 0;
    }
    return p;
}

void flux_http_close(uint64_t handle) {
    Response *response = (Response *)(uintptr_t)handle;
    free(response->headers.data);
    free(response->body.data);
    free(response);
}

uint64_t flux_http_get(const uint8_t *url, size_t url_len, const uint8_t *etag,
                       size_t etag_len, uint64_t limit, int32_t json) {
    if (!ready() || !url_len || limit > SIZE_MAX / 2 || etag_len > 8192) return 0;
    Response *response = calloc(1, sizeof(*response));
    if (!response) return 0;
    response->body.limit = (size_t)limit;
    response->headers.limit = 128 * 1024;
    response->status = -CURLE_FAILED_INIT;
    CURL *curl = CURL_API(easy_init)();
    char *address = copy_string(url, url_len);
    struct curl_slist *headers = NULL;
    if (!curl || !address) goto finish;
    if (json) {
        headers = CURL_API(slist_append)(NULL, "Accept: application/vnd.pub.v2+json");
        if (!headers) goto finish;
        if (etag_len) {
            if (memchr(etag, 0, etag_len) || memchr(etag, '\r', etag_len) || memchr(etag, '\n', etag_len)) goto finish;
            char condition[8208] = "If-None-Match: ";
            memcpy(condition + 15, etag, etag_len);
            condition[15 + etag_len] = 0;
            struct curl_slist *next = CURL_API(slist_append)(headers, condition);
            if (!next) goto finish;
            headers = next;
        }
    }
    CURLcode code;
#define OPT(key, value) do { code = CURL_API(easy_setopt)(curl, (key), (value)); if (code) goto curl_error; } while (0)
    OPT(CURLOPT_URL, address);
    OPT(CURLOPT_USERAGENT, "flux/0.3.1 (native pub client)");
    OPT(CURLOPT_HTTPHEADER, headers);
    OPT(CURLOPT_NOSIGNAL, 1L);
    OPT(CURLOPT_TIMEOUT, json ? 60L : 120L);
    OPT(CURLOPT_FOLLOWLOCATION, 1L);
    OPT(CURLOPT_MAXREDIRS, 10L);
    char *colon = strchr(address, ':');
    int starts_http = colon && colon - address == 4 &&
        (address[0] | 32) == 'h' && (address[1] | 32) == 't' &&
        (address[2] | 32) == 't' && (address[3] | 32) == 'p';
#if LIBCURL_VERSION_NUM >= 0x075500
    OPT(CURLOPT_PROTOCOLS_STR, "http,https");
    OPT(CURLOPT_REDIR_PROTOCOLS_STR, starts_http ? "http,https" : "https");
#else
    OPT(CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    OPT(CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTPS | (starts_http ? CURLPROTO_HTTP : 0)));
#endif
    if (json) OPT(CURLOPT_ACCEPT_ENCODING, "");
    OPT(CURLOPT_WRITEFUNCTION, body_cb);
    OPT(CURLOPT_WRITEDATA, response);
    OPT(CURLOPT_HEADERFUNCTION, header_cb);
    OPT(CURLOPT_HEADERDATA, response);
#undef OPT
    code = CURL_API(easy_perform)(curl);
    if (code) goto curl_error;
    long status = 0;
    code = CURL_API(easy_getinfo)(curl, CURLINFO_RESPONSE_CODE, &status);
    if (code) goto curl_error;
    response->status = (int32_t)status;
    goto finish;

curl_error:
    response->status = -(int32_t)code;
finish:
    CURL_API(slist_free_all)(headers);
    if (curl) CURL_API(easy_cleanup)(curl);
    free(address);
    return (uint64_t)(uintptr_t)response;
}

int32_t flux_http_status(uint64_t handle) {
    return ((Response *)(uintptr_t)handle)->status;
}

static const Buffer *response_buffer(uint64_t handle, int32_t headers) {
    const Response *response = (const Response *)(uintptr_t)handle;
    return headers ? &response->headers : &response->body;
}

uint64_t flux_http_len(uint64_t handle, int32_t headers) {
    return response_buffer(handle, headers)->len;
}

void flux_http_copy(uint64_t handle, int32_t headers, uint8_t *out, size_t n) {
    const Buffer *buf = response_buffer(handle, headers);
    if (n == buf->len && n) memcpy(out, buf->data, n);
}
