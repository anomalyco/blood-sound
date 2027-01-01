/*
 * alloc_watch.c: Linux LD_PRELOAD allocator interposer counting malloc/calloc/realloc/free
 * on the calling thread while armed via bs_alloc_watch_begin() / bs_alloc_watch_end().
 *
 * Uses a small static bootstrap buffer for calloc() during dlsym(RTLD_NEXT, ...) so
 * glibc's dynamic linker never recurses.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef void *(*fn_malloc_t)(size_t);
typedef void *(*fn_calloc_t)(size_t, size_t);
typedef void *(*fn_realloc_t)(void *, size_t);
typedef void (*fn_free_t)(void *);

static fn_malloc_t real_malloc = NULL;
static fn_calloc_t real_calloc = NULL;
static fn_realloc_t real_realloc = NULL;
static fn_free_t real_free = NULL;
static bool g_resolving = false;

static unsigned char g_boot_buf[8192];
static size_t g_boot_pos = 0;

static _Thread_local bool tls_armed = false;
static _Thread_local uint64_t tls_calls = 0;
static _Thread_local uint64_t tls_bytes = 0;

static void resolve_real(void) {
    if (real_malloc && real_calloc && real_realloc && real_free) return;
    g_resolving = true;
    real_malloc = (fn_malloc_t)dlsym(RTLD_NEXT, "malloc");
    real_calloc = (fn_calloc_t)dlsym(RTLD_NEXT, "calloc");
    real_realloc = (fn_realloc_t)dlsym(RTLD_NEXT, "realloc");
    real_free = (fn_free_t)dlsym(RTLD_NEXT, "free");
    g_resolving = false;
}

__attribute__((visibility("default")))
void bs_alloc_watch_begin(void) {
    resolve_real();
    tls_calls = 0;
    tls_bytes = 0;
    tls_armed = true;
}

__attribute__((visibility("default")))
uint64_t bs_alloc_watch_end(uint64_t *bytes_out) {
    tls_armed = false;
    if (bytes_out) *bytes_out = tls_bytes;
    return tls_calls;
}

__attribute__((visibility("default")))
void *malloc(size_t sz) {
    if (!real_malloc) resolve_real();
    if (tls_armed && !g_resolving) {
        ++tls_calls;
        tls_bytes += (uint64_t)sz;
    }
    return real_malloc(sz);
}

__attribute__((visibility("default")))
void *calloc(size_t n, size_t sz) {
    if (g_resolving) {
        size_t total = n * sz;
        size_t aligned = (total + 15u) & ~(size_t)15u;
        if (g_boot_pos + aligned > sizeof(g_boot_buf)) return NULL;
        void *p = g_boot_buf + g_boot_pos;
        g_boot_pos += aligned;
        memset(p, 0, total);
        return p;
    }
    if (!real_calloc) resolve_real();
    if (tls_armed) {
        ++tls_calls;
        tls_bytes += (uint64_t)(n * sz);
    }
    return real_calloc(n, sz);
}

__attribute__((visibility("default")))
void *realloc(void *ptr, size_t sz) {
    if (!real_realloc) resolve_real();
    if (tls_armed && !g_resolving) {
        ++tls_calls;
        tls_bytes += (uint64_t)sz;
    }
    return real_realloc(ptr, sz);
}

__attribute__((visibility("default")))
void free(void *ptr) {
    if (!ptr) return;
    if ((unsigned char *)ptr >= g_boot_buf && (unsigned char *)ptr < g_boot_buf + sizeof(g_boot_buf)) {
        return;
    }
    if (!real_free) resolve_real();
    if (tls_armed && !g_resolving) {
        ++tls_calls;
    }
    real_free(ptr);
}
