/* LhEnc.c -- LZH encoder for LHA (-lh5-) and ARJ (method 1)
2026-12-28 : Marcin Labenski : Public domain */

#include <stdlib.h>
#include <string.h>

#include "LhEnc.h"

const CLhEncParams k_LhEnc_Lh5 = { 8192, 8190, 14, 4 };
const CLhEncParams k_LhEnc_Arj = { 32768, 26000, 17, 5 };

#define MAX_WINDOW 32768
#define MIN_MATCH  3
#define MAX_MATCH  256
#define HASH_SIZE  32768
#define MAX_CHAIN  256
#define BLOCK      16384            /* tokens per Huffman block */
#define NC         510              /* literals + match lengths */
#define MAX_NP     17               /* distance classes */
#define NT         19               /* code-length alphabet */
#define MAX_BITS   16

typedef struct { uint8_t *p; size_t len, cap; uint32_t acc; int bits, full; } bitout;
typedef struct { uint16_t sym, dist; } token; /* dist is distance - 1 */

/* Output is capped: once it is no smaller than the input, we give up. */
static void put(bitout *b, int n, uint32_t v)
{
    while (n-- > 0) {
        b->acc = b->acc << 1 | ((v >> n) & 1);
        if (++b->bits == 8) {
            if (b->len < b->cap) b->p[b->len++] = (uint8_t)b->acc;
            else b->full = 1;
            b->bits = 0;
            b->acc = 0;
        }
    }
}

typedef struct { uint32_t f; int id; } leaf;

static int leaf_cmp(const void *a, const void *b)
{
    const leaf *x = a, *y = b;
    if (x->f != y->f) return x->f < y->f ? -1 : 1;
    return x->id - y->id;
}

/* Computes length-limited canonical codes. Returns the symbol if at most one
 * is used (it then takes zero bits), otherwise -1. */
static int make_codes(const uint32_t *freq, int n, uint8_t *len, uint16_t *code)
{
    leaf l[NC];
    uint32_t f[2 * NC], scale = 0;
    int parent[2 * NC], depth[2 * NC], used = 0, only = 0, max;

    memset(len, 0, (size_t)n);
    memset(code, 0, (size_t)n * sizeof *code);
    for (int i = 0; i < n; i++)
        if (freq[i]) { only = i; used++; }
    if (used <= 1) return only;

    do { /* flatten the frequencies until the tree is shallow enough */
        int k = 0, a = 0, b, end;
        for (int i = 0; i < n; i++)
            if (freq[i]) { l[k].f = (freq[i] >> scale) + 1; l[k++].id = i; }
        qsort(l, (size_t)k, sizeof *l, leaf_cmp);
        for (int i = 0; i < k; i++) f[i] = l[i].f;
        b = end = k;
        while (end < 2 * k - 1) {
            int pick[2];
            for (int j = 0; j < 2; j++)
                pick[j] = (a < k && (b >= end || f[a] <= f[b])) ? a++ : b++;
            f[end] = f[pick[0]] + f[pick[1]];
            parent[pick[0]] = parent[pick[1]] = end++;
        }
        depth[end - 1] = 0;
        max = 0;
        for (int i = end - 2; i >= 0; i--) {
            depth[i] = depth[parent[i]] + 1;
            if (depth[i] > max) max = depth[i];
        }
        scale++;
    } while (max > MAX_BITS);

    for (int i = 0; i < used; i++) len[l[i].id] = (uint8_t)depth[i];
    for (uint32_t bits = 1, c = 0; bits <= MAX_BITS; bits++, c <<= 1)
        for (int i = 0; i < n; i++)
            if (len[i] == bits) code[i] = (uint16_t)c++;
    return -1;
}

/* A Huffman table: symbol counts go in, a canonical code comes out. */
typedef struct
{
    uint32_t freq[NC];
    uint8_t len[NC];
    uint16_t code[NC];
    int only; /* the symbol, if at most one is used; otherwise -1 */
} table;

static void build(table *t, int size)
{
    t->only = make_codes(t->freq, size, t->len, t->code);
}

static void put_symbol(bitout *b, const table *t, int sym)
{
    put(b, t->len[sym], t->code[sym]);
}

/* Number of table entries to store: trailing unused symbols are left out. */
static int stored_size(const table *t, int size)
{
    int last = 0;
    for (int i = 0; i < size; i++)
        if (t->len[i]) last = i + 1;
    return last;
}

/* Lengths 0-6 are plain 3-bit numbers. From 7 up, it is the number 7, then a
 * 1 bit for each step above 7, then a 0 bit. */
static void put_plain_length(bitout *b, int length)
{
    put(b, 3, (uint32_t)(length < 7 ? length : 7));
    if (length < 7) return;
    for (int above = length - 7; above > 0; above--) put(b, 1, 1);
    put(b, 1, 0);
}

/* Stores the table for distances, or the one that packs the main table. The
 * latter has a 2-bit field after its third entry (has_skip), which tells how
 * many of the next three entries are unused and therefore not stored. */
static void put_small_table(bitout *b, const table *t, int size, int width, int has_skip)
{
    int stored, i = 0;

    if (t->only >= 0) {
        put(b, width, 0);
        put(b, width, (uint32_t)t->only);
        return;
    }
    stored = stored_size(t, size);
    put(b, width, (uint32_t)stored);
    if (has_skip && stored >= 3) {
        int skip = !t->len[3] ? !t->len[4] ? !t->len[5] ? 3 : 2 : 1 : 0;
        for (; i < 3; i++) put_plain_length(b, t->len[i]);
        put(b, 2, (uint32_t)skip);
        i += skip;
    }
    for (; i < stored; i++) put_plain_length(b, t->len[i]);
}

/* The main table is itself packed, as a list of these. Symbol 0 is an unused
 * entry, 1 and 2 are runs of 3-18 and 20-531 unused entries, and anything
 * higher is a code length plus 2. */
typedef struct { uint8_t sym, width; uint16_t extra; } item;

static item *add_unused(item *out, int run)
{
    int single = run < 3 ? run : run == 19; /* neither kind of run can hold 19 */
    item it = { 0, 0, 0 };

    run -= single;
    while (single--) *out++ = it;
    if (run >= 20) { it.sym = 2; it.width = 9; it.extra = (uint16_t)(run - 20); }
    else if (run)  { it.sym = 1; it.width = 4; it.extra = (uint16_t)(run - 3); }
    if (run) *out++ = it;
    return out;
}

static void put_main_table(bitout *b, const table *t)
{
    item list[NC], *end = list;
    table packer;
    int stored, unused = 0;

    if (t->only >= 0) { /* an empty packing table, then the symbol itself */
        put(b, 5 + 5 + 9, 0);
        put(b, 9, (uint32_t)t->only);
        return;
    }
    stored = stored_size(t, NC);
    for (int i = 0; i < stored; i++) {
        item it = { 0, 0, 0 };
        if (!t->len[i]) { unused++; continue; }
        end = add_unused(end, unused);
        unused = 0;
        it.sym = (uint8_t)(t->len[i] + 2);
        *end++ = it;
    }

    memset(packer.freq, 0, sizeof packer.freq);
    for (const item *p = list; p < end; p++) packer.freq[p->sym]++;
    build(&packer, NT);
    put_small_table(b, &packer, NT, 5, 1);
    put(b, 9, (uint32_t)stored);
    for (const item *p = list; p < end; p++) {
        put_symbol(b, &packer, p->sym);
        put(b, p->width, p->extra);
    }
}

/* A distance is stored as its number of significant bits, then those bits
 * without the leading 1. */
static int significant_bits(unsigned d)
{
    int c = 0;
    for (int step = 8; step; step >>= 1)
        if (d >> (c + step)) c += step;
    return d ? c + 1 : 0;
}

static void put_block(const CLhEncParams *cfg, bitout *b, const token *t, int n)
{
    table syms, dists;
    const token *end = t + n;

    if (!n) return;
    memset(syms.freq, 0, sizeof syms.freq);
    memset(dists.freq, 0, sizeof dists.freq);
    for (const token *p = t; p < end; p++) {
        syms.freq[p->sym]++;
        if (p->sym >= 256) dists.freq[significant_bits(p->dist)]++;
    }
    build(&syms, NC);
    build(&dists, cfg->np);

    put(b, 16, (uint32_t)n);
    put_main_table(b, &syms);
    put_small_table(b, &dists, cfg->np, cfg->np_bits, 0);
    for (const token *p = t; p < end; p++) {
        int bits;
        put_symbol(b, &syms, p->sym);
        if (p->sym < 256) continue;
        bits = significant_bits(p->dist);
        put_symbol(b, &dists, bits);
        if (bits > 1) put(b, bits - 1, p->dist - (1u << (bits - 1)));
    }
}

/* Older versions of unar (such as 1.10.1) peek past the last code and can fail
 * if few unused bits remain in the final byte. Padding bytes are not an option:
 * 7-Zip and libarchive reject them. Instead, when the data ends too tightly,
 * give the first few tokens a block of their own, which changes the length and
 * is still a perfectly ordinary stream. */
#define SPARE_BITS 4
static void put_last_block(const CLhEncParams *cfg, bitout *b, const token *t, int n)
{
    const bitout start = *b;
    for (int k = 0; k < n && k <= 16; k++) {
        *b = start;
        put_block(cfg, b, t, k);
        put_block(cfg, b, t + k, n - k);
        if (b->bits >= 1 && b->bits <= 8 - SPARE_BITS) return;
    }
    *b = start; /* no luck: still valid for other unpackers */
    put_block(cfg, b, t, n);
}

typedef struct { int32_t head[HASH_SIZE], prev[MAX_WINDOW]; } matcher;

static unsigned hash3(const uint8_t *p)
{
    return ((p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16) * 0x9E3779B1u) >> 17;
}

static void insert(const CLhEncParams *cfg, matcher *m, const uint8_t *s, size_t n, size_t i)
{
    if (i + MIN_MATCH > n) return;
    unsigned h = hash3(s + i);
    m->prev[i % (size_t)cfg->window] = m->head[h];
    m->head[h] = (int32_t)i;
}

static int find(const CLhEncParams *cfg, const matcher *m, const uint8_t *s, size_t n, size_t i, unsigned *dist)
{
    int best = 0, limit, chain = MAX_CHAIN;
    if (i + MIN_MATCH > n) return 0;
    limit = n - i < MAX_MATCH ? (int)(n - i) : MAX_MATCH;
    for (int32_t p = m->head[hash3(s + i)];
         p >= 0 && i - (size_t)p <= (size_t)cfg->max_dist && chain--; p = m->prev[p % cfg->window]) {
        int k = 0;
        if (best && s[(size_t)p + (size_t)best] != s[i + (size_t)best]) continue;
        while (k < limit && s[(size_t)p + (size_t)k] == s[i + (size_t)k]) k++;
        if (k > best) {
            best = k;
            *dist = (unsigned)(i - (size_t)p);
            if (k == limit) break;
        }
    }
    return best >= MIN_MATCH ? best : 0;
}

long LhEnc_Encode(const CLhEncParams *cfg, const uint8_t *s, size_t n, uint8_t *out,
    LhEnc_Progress progress, void *ctx)
{
    matcher *m = malloc(sizeof *m);
    token *t = malloc(BLOCK * sizeof *t);
    bitout b = {0};
    int count = 0, len;
    unsigned dist = 0;

    if (!m || !t) { free(m); free(t); return LHENC_MEM; }
    memset(m->head, 0xFF, sizeof m->head);
    b.p = out;
    b.cap = n;

    len = find(cfg, m, s, n, 0, &dist);
    for (size_t i = 0; i < n && !b.full;) {
        unsigned nd = 0;
        int nl;
        insert(cfg, m, s, n, i);
        nl = i + 1 < n && len < MAX_MATCH ? find(cfg, m, s, n, i + 1, &nd) : 0;
        if (len && len >= nl) {
            t[count].sym = (uint16_t)(len - MIN_MATCH + 256);
            t[count++].dist = (uint16_t)(dist - 1);
            for (int k = 1; k < len; k++) insert(cfg, m, s, n, i + (size_t)k);
            i += (size_t)len;
            len = i < n ? find(cfg, m, s, n, i, &dist) : 0;
        } else { /* literal: the next position matches better, or none does */
            t[count].sym = s[i];
            t[count++].dist = 0;
            i++;
            len = nl;
            dist = nd;
        }
        if (count == BLOCK) {
            put_block(cfg, &b, t, count);
            count = 0;
            if (progress && progress(ctx, i, b.len)) {
                free(m);
                free(t);
                return LHENC_ABORT;
            }
        }
    }
    put_last_block(cfg, &b, t, count);
    if (b.bits) put(&b, 8 - b.bits, 0);
    free(m);
    free(t);
    return b.full || b.len >= n ? 0 : (long)b.len;
}
