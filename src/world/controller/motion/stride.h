#ifndef TANDEM_STATION_STRIDE_H
#define TANDEM_STATION_STRIDE_H

/* The displacement includes a physical correction. Its fourth component is not a normalized leg
 * direction. */
typedef struct {
    uint8_t hi[3][3], lanes, lo[5], spare;
} ODStride;

enum { OS_SCALE = 1600, OS_BOUND = 1680 };

_Static_assert(sizeof(ODStride) == 16, "stride channel");

static inline int od_axis(const ODStride *m, unsigned j, unsigned k) {
    unsigned p = 3 * j + k;
    unsigned u = ((unsigned)m->hi[j][k] << 4) | ((m->lo[p / 2] >> ((p % 2) * 4)) & 15u);
    return u >= 2048 ? (int)u - 4096 : (int)u;
}

static inline bool od_good_stride(const ODStride *m) {
    if ((m->lanes && m->lanes != 7) || m->spare || (m->lo[4] & 0xf0))
        return false;
    for (unsigned j = 0; j < 3; j++) {
        int x = od_axis(m, j, 0), y = od_axis(m, j, 1), z = od_axis(m, j, 2);
        if (!m->lanes && (x || y || z))
            return false;
        if (y < -OS_BOUND || y > OS_BOUND || x < -OS_BOUND || x > OS_BOUND || z < -OS_BOUND
            || z > OS_BOUND || x * x + z * z > (OS_BOUND + 1) * (OS_BOUND + 1))
            return false;
    }
    return true;
}

static inline bool od_pack_stride(ODStride *out, const float v[3][4]) {
    ODStride m = {.lanes = 7};
    for (unsigned j = 0; j < 3; j++) {
        for (unsigned k = 0; k < 3; k++) {
            if (!(fabsf(v[j][k]) <= 1.05f))
                return false;
            unsigned u = (unsigned)(int)lroundf(v[j][k] * OS_SCALE) & 4095u;
            unsigned p = 3 * j + k;
            m.hi[j][k] = (uint8_t)(u >> 4);
            m.lo[p / 2] |= (uint8_t)((u & 15u) << ((p % 2) * 4));
        }
        if ((double)v[j][0] * v[j][0] + (double)v[j][2] * v[j][2] > 1.102501)
            return false;
    }
    if (!od_good_stride(&m))
        return false;
    *out = m;
    return true;
}

static inline void od_unpack_stride(const ODStride *in, float v[3][4]) {
    for (unsigned j = 0; j < 3; j++) {
        for (unsigned k = 0; k < 3; k++)
            v[j][k] = (float)od_axis(in, j, k) / OS_SCALE;
        v[j][3] = 0.f;
    }
}
#endif
