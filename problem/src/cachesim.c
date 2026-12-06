/* cachesim.c — FROZEN. Fully associative LRU cache model for the second cost measure.
 * SA_CS_LINES lines of SA_CS_LINE bytes (64 KiB). Exact LRU: hash chains + doubly linked list. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SA_CS_LINE 64
#define SA_CS_LINES 1024
#define SA_CS_HASH 4096

int sa_cs_on;
uint64_t sa_cs_touches, sa_cs_misses;

static uintptr_t line_of[SA_CS_LINES];
static int prev_[SA_CS_LINES], next_[SA_CS_LINES], hnext[SA_CS_LINES], head = -1, tail = -1, used;
static int hash_head[SA_CS_HASH];
static int inited;

static unsigned hsh(uintptr_t l) { return (unsigned)((l * 0x9E3779B97F4A7C15ull) >> 52) & (SA_CS_HASH - 1); }

void sa_cs_reset(void) {
    for (int i = 0; i < SA_CS_HASH; i++) hash_head[i] = -1;
    head = tail = -1; used = 0; sa_cs_touches = sa_cs_misses = 0; inited = 1;
}

static void unlink_lru(int s) {
    if (prev_[s] >= 0) next_[prev_[s]] = next_[s]; else head = next_[s];
    if (next_[s] >= 0) prev_[next_[s]] = prev_[s]; else tail = prev_[s];
}
static void push_front(int s) {
    prev_[s] = -1; next_[s] = head;
    if (head >= 0) prev_[head] = s; else tail = s;
    head = s;
}
static void hash_remove(int s) {
    unsigned h = hsh(line_of[s]);
    int *p = &hash_head[h];
    while (*p != s) p = &hnext[*p];
    *p = hnext[s];
}

void sa_cs_touch(const void *addr) {
    if (!inited) sa_cs_reset();
    uintptr_t l = (uintptr_t)addr / SA_CS_LINE;
    sa_cs_touches++;
    unsigned h = hsh(l);
    for (int s = hash_head[h]; s >= 0; s = hnext[s]) {
        if (line_of[s] == l) {
            if (s != head) { unlink_lru(s); push_front(s); }
            return;
        }
    }
    sa_cs_misses++;
    int s;
    if (used < SA_CS_LINES) s = used++;
    else { s = tail; unlink_lru(s); hash_remove(s); }
    line_of[s] = l;
    hnext[s] = hash_head[h]; hash_head[h] = s;
    push_front(s);
}
