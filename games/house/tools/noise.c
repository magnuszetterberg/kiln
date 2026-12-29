// The three functions of noise.py that take nearly all of the time, with the same tables and the same results.
// noise.py compiles this by itself if there is a C compiler, and does without it if there is none.
#include <math.h>
#include <stdint.h>

#define MASK 4095

static const int32_t *table;
static const float *gx, *gy, *ball, *value;

void setup(const int32_t *t, const float *x, const float *y, const float *b, const float *v) {
    table = t, gx = x, gy = y, ball = b, value = v;
}

static inline float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }

static inline int32_t scramble(int32_t ix, int32_t iy, int32_t seed) {
    return table[(table[(ix + seed * 131) & MASK] + iy) & MASK];
}

static inline int32_t around(int32_t i, int32_t wrap) { return wrap ? ((i % wrap) + wrap) % wrap : i; }

void flat(const float *x, const float *y, float *out, int64_t count, int32_t seed, int32_t wrap) {
    for (int64_t k = 0; k < count; ++k) {
        const float x0 = floorf(x[k]), y0 = floorf(y[k]), fx = x[k] - x0, fy = y[k] - y0;
        const int32_t ix = (int32_t)x0, iy = (int32_t)y0;
        const float u = fade(fx), v = fade(fy);
        float sum = 0;
        for (int dy = 0; dy < 2; ++dy)
            for (int dx = 0; dx < 2; ++dx) {
                const int32_t h = scramble(around(ix + dx, wrap), around(iy + dy, wrap), seed);
                sum += (dx ? u : 1 - u) * (dy ? v : 1 - v) * (gx[h] * (fx - dx) + gy[h] * (fy - dy));
            }
        out[k] = sum * 1.5f;
    }
}

void solid(const float *p, float scale, float *out, int64_t count, int32_t seed) {
    for (int64_t k = 0; k < count; ++k) {
        float f[3], w[3];
        int32_t i[3];
        for (int a = 0; a < 3; ++a) {
            const float q = p[k * 3 + a] * scale, q0 = floorf(q);
            f[a] = q - q0, i[a] = (int32_t)q0, w[a] = fade(f[a]);
        }
        float sum = 0;
        for (int dz = 0; dz < 2; ++dz) {
            const int32_t layer = table[(i[2] + dz + seed * 57) & MASK];
            for (int dy = 0; dy < 2; ++dy) {
                const int32_t row = table[(layer + i[1] + dy) & MASK];
                const float wy = (dy ? w[1] : 1 - w[1]) * (dz ? w[2] : 1 - w[2]);
                for (int dx = 0; dx < 2; ++dx) {
                    const float *g = ball + 3 * table[(row + i[0] + dx) & MASK];
                    sum += (dx ? w[0] : 1 - w[0]) * wy * (g[0] * (f[0] - dx) + g[1] * (f[1] - dy) + g[2] * (f[2] - dz));
                }
            }
        }
        out[k] = sum * 1.6f;
    }
}

void cells(const float *x, const float *y, float *border, float *nearest, float *number, int64_t count, int32_t seed, float jitter) {
    for (int64_t k = 0; k < count; ++k) {
        const float x0 = floorf(x[k]), y0 = floorf(y[k]);
        const int32_t ix = (int32_t)x0, iy = (int32_t)y0;
        float first = 9, second = 9;
        int32_t label = 0;
        for (int dy = -1; dy < 2; ++dy)
            for (int dx = -1; dx < 2; ++dx) {
                const int32_t h = scramble(ix + dx, iy + dy, seed);
                const float px = x0 + dx + 0.5f + jitter * (value[h] - 0.5f) - x[k];
                const float py = y0 + dy + 0.5f + jitter * (value[table[h]] - 0.5f) - y[k];
                const float d = sqrtf(px * px + py * py);
                if (d < first)
                    second = first, first = d, label = h;
                else if (d < second)
                    second = d;
            }
        border[k] = (second - first) * 0.5f, nearest[k] = first, number[k] = value[table[label]];
    }
}
