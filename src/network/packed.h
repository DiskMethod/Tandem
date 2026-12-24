#ifndef TANDEM_TRANSPORT_PACKED_H
#define TANDEM_TRANSPORT_PACKED_H
#include "network/flow.h"

/* Stateless sparse snapshots. Each outer byte indicates nonempty 8-byte
   words in the next 64 plain bytes. Each present word starts with a
   nonzero-byte mask followed by just those bytes. No dictionary, prior
   packet, heap allocation, or change to the in-memory frame layout.
   Limit this representation to small gameplay frames. Never pack the
   handshake, controls, recovery, accounts or user-created assembly. */
enum { TC_PACKED = 0x8000, TC_SAVING = 16, TC_PACK_MIN = 96 };

static inline bool tc_packable(uint16_t kind, size_t n) {
    return n >= TC_PACK_MIN && n <= TC_SMALL
           && ((kind >= 32 && kind <= 39) || kind == 64 || (kind >= 97 && kind <= 101));
}

static inline size_t tc_sparse(uint8_t *dst, const uint8_t *src, size_t n) {
    if (n < TC_PACK_MIN || n > TC_SMALL)
        return 0;
    const size_t max = n - TC_SAVING;
    size_t k = 0;
    for (size_t lo = 0; lo < n; lo += 64) {
        if (k == max)
            return 0;
        size_t group = k++;
        unsigned words = 0;
        for (unsigned w = 0; w < 8 && lo + 8 * w < n; w++) {
            size_t p = lo + 8 * w;
            unsigned len = n - p < 8 ? (unsigned)(n - p) : 8;
            uint64_t bits = 0;
            if (len == 8)
                memcpy(&bits, src + p, 8);
            else
                memcpy(&bits, src + p, len);
            if (!bits)
                continue;
            if (k == max)
                return 0;
            words |= 1u << w;
            size_t a = k++;
            unsigned bytes = 0;
            for (unsigned j = 0; j < len; j++)
                if (src[p + j]) {
                    if (k == max)
                        return 0;
                    bytes |= 1u << j;
                    dst[k++] = src[p + j];
                }
            dst[a] = (uint8_t)bytes;
        }
        dst[group] = (uint8_t)words;
    }
    return k;
}

/* Never advance the receipt clock until the entire envelope, including
   the unused bits of a partial group, has been checked. The ordinary
   type-specific state validators still run on the recovered bytes. */
static inline bool tc_restore(uint8_t *dst, size_t plain, const uint8_t *src, size_t size) {
    if (!dst || !src || plain < TC_PACK_MIN || plain > TC_SMALL || !size
        || size > plain - TC_SAVING)
        return false;
    memset(dst, 0, plain);
    size_t k = 0;
    for (size_t lo = 0; lo < plain; lo += 64) {
        if (k >= size)
            return false;
        unsigned words = src[k++];
        for (unsigned w = 0; words; w++, words >>= 1) {
            if (!(words & 1))
                continue;
            size_t p = lo + 8 * w;
            if (p >= plain || k >= size)
                return false;
            unsigned bytes = src[k++];
            if (!bytes)
                return false;
            for (unsigned j = 0; bytes; j++, bytes >>= 1)
                if (bytes & 1) {
                    if (p + j >= plain || k >= size || !src[k])
                        return false;
                    dst[p + j] = src[k++];
                }
        }
    }
    return k == size;
}

/* Caller already checked tc_len and set h.bytes to the original length.
   flags carries the *plain* size only on a packed message. */
static inline void tc_encode(TcPacket *out, const void *data) {
    TcHead *header = &out->h;
    size_t n = header->bytes;
    size_t written = tc_packable(header->kind, n) ? tc_sparse(out->data, data, n) : 0;
    if (written) {
        header->flags = (uint16_t)(TC_PACKED | n);
        header->bytes = (uint16_t)written;
    } else if (n)
        memcpy(out->data, data, n);
}

static inline bool tc_decode(TcHead *header, const void *data, size_t n, uint8_t dst[TC_SMALL]) {
    unsigned plain = header->flags & ~TC_PACKED;
    if (header->version != TC_VERSION || !(header->flags & TC_PACKED) || header->bytes != n
        || header->term || header->reliable > 1 || !tc_packable(header->kind, plain)
        || !tc_restore(dst, plain, data, n))
        return false;
    header->flags = 0;
    header->bytes = (uint16_t)plain;
    return true;
}
#endif
