#ifndef BENCH_LINK_H
#define BENCH_LINK_H
#include <stdbool.h>
#include <stdint.h>

/* Bench uplink. A continuous low tone spaces bursts of a higher tone.
 * High-tone lengths encode sync, zero and one. All 16 ID bits are payload. */
enum { UNIT_MS = 160 };
static inline uint16_t id_crc(uint16_t id)
{
    uint16_t crc = 0xffff;
    for (int bit = 15; bit >= 0; --bit) {
        bool feedback = ((crc >> 15) ^ (id >> bit)) & 1u;
        crc <<= 1;
        if (feedback) crc ^= 0x1021;
    }
    return crc;
}
typedef struct {
    int level;
    uint32_t changed, last_seen, word, frames, rejected;
    unsigned bits;
    bool synced;
    uint16_t id;
} IdReader;
static inline void id_sample(IdReader *d, int level, uint32_t ms)
{
    if (ms - d->last_seen > 90) { d->level = -1; d->synced = false; }
    if (level < 0) return;
    d->last_seen = ms;
    if (level == d->level) return;
    uint32_t width = ms - d->changed;
    int prev = d->level;
    d->level = level;
    d->changed = ms;
    if (prev != 1 || level != 0) return;
    if (width >= 525 && width <= 760) {
        d->synced = true;
        d->bits = 0;
        d->word = 0;
        return;
    }
    if (!d->synced) return;
    bool one = width >= 250 && width <= 398;
    if (!one && (width < 93 || width > 226)) {
        d->synced = false;
        ++d->rejected;
        return;
    }
    d->word = (d->word << 1) | (unsigned)one;
    if (++d->bits == 32) {
        uint16_t id = (uint16_t)(d->word >> 16);
        if (id_crc(id) == (uint16_t)d->word) { d->id = id; ++d->frames; }
        else ++d->rejected;
        d->synced = false;
    }
}
#endif
