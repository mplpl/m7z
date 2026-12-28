/* LhEnc.h -- LZH encoder for LHA (-lh5-) and ARJ (method 1)
2026-12-28 : Marcin Labenski : Public domain */

#ifndef __LH_ENC_H
#define __LH_ENC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int window, max_dist, np, np_bits; } CLhEncParams;

extern const CLhEncParams k_LhEnc_Lh5;
extern const CLhEncParams k_LhEnc_Arj;

#define LHENC_MEM   (-1)
#define LHENC_ABORT (-2)

/* Return non-zero to stop. */
typedef int (*LhEnc_Progress)(void *ctx, size_t inSize, size_t outSize);

/* out must hold n bytes; n must be below 2 GB. Returns the packed size, 0 if
   the data does not get smaller (store it instead), or LHENC_MEM / LHENC_ABORT. */
long LhEnc_Encode(const CLhEncParams *cfg, const uint8_t *s, size_t n, uint8_t *out,
    LhEnc_Progress progress, void *ctx);

#ifdef __cplusplus
}
#endif

#endif
