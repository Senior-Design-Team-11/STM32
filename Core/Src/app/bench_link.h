#ifndef BENCH_LINK_H
#define BENCH_LINK_H
#include <stdbool.h>
#include <stdint.h>

// this is the TAG ID DECODER the part that turns tone timing into an actual id number
// bench_dsp.h tells us which tone is on rn (0 = low 1 = high -1 = cant tell)
// this file works like a stopwatch it times how long each burst of HIGH tone lasts and that length is the data
//
// what the tag sends (all in units of about 160ms)
//   sync = 4 units of high tone then 1 unit of low   means a new id is starting
//   0    = 1 unit of high tone then 1 unit of low
//   1    = 2 units of high tone then 1 unit of low
// after a sync comes 32 bits msb first the 16 bit id then its 16 bit crc
// the low tone is just the spacer between bursts so we only measure the high parts

// one timing unit in ms (the tags real unit is 159.744ms close enough)
enum { UNIT_MS = 160 };

// works out the crc16 (ccitt false version poly 0x1021 start 0xffff) for a 16 bit id
// the tag does the exact same math so if our answer matches the crc it sent the id came through clean
// this crc catches every single bit error which is one of our requirements (tag tidr 2.2)
static inline uint16_t id_crc(uint16_t id)
{
    uint16_t crc = 0xffff;
    // go through the id one bit at a time starting from the top bit
    for (int bit = 15; bit >= 0; --bit) {
        // feedback = top bit of the crc xor the next id bit
        bool feedback = ((crc >> 15) ^ (id >> bit)) & 1u;
        crc <<= 1;
        // if feedback is 1 mix in the polynomial
        if (feedback) crc ^= 0x1021;
    }
    return crc;
}

// everything the decoder needs to remember between captures
typedef struct {
    int level;            // which tone we think is on rn -1 unknown 0 low 1 high
    uint32_t changed,     // time in ms when the tone last switched
             last_seen,   // time in ms of the last good reading
             word,        // the bits collected so far get shifted in from the right
             frames,      // how many ids passed the crc (the screen shows this)
             rejected;    // how many times something didnt fit (bad burst length or bad crc)
    unsigned bits;        // how many bits weve got so far in this frame (need 32)
    bool synced;          // true once we saw a sync burst so we know where the frame starts
    uint16_t id;          // the last id that passed the crc
} IdReader;

// call this once per capture with the tone decision (level) and the time in ms
// it only does real work when the tone switches from high back to low
static inline void id_sample(IdReader *d, int level, uint32_t ms)
{
    // if we went more than 90ms without a good reading our timing cant be trusted
    // so forget what tone we were on and wait for the next sync
    if (ms - d->last_seen > 90) { d->level = -1; d->synced = false; }
    // -1 means cant tell (or the capture was late) so just skip this one
    if (level < 0) return;
    d->last_seen = ms;
    // same tone as before nothing changed so nothing to time yet
    if (level == d->level) return;

    // the tone switched work out how long the old tone lasted
    // unsigned subtraction so this still works even if the ms count wraps around
    uint32_t width = ms - d->changed;
    int prev = d->level;
    d->level = level;
    d->changed = ms;
    // we only care about the moment HIGH ends and LOW starts thats when we know how long the high burst was
    if (prev != 1 || level != 0) return;

    // the 3 timing windows below dont overlap so any burst length can only mean one thing
    // 525 to 760ms = about 4 units = SYNC so start a fresh frame
    if (width >= 525 && width <= 760) {
        d->synced = true;
        d->bits = 0;
        d->word = 0;
        return;
    }
    // no sync yet means we dont know where the frame starts so ignore bits until we get one
    if (!d->synced) return;

    // 250 to 398ms = about 2 units = a 1 bit
    bool one = width >= 250 && width <= 398;
    // 93 to 226ms = about 1 unit = a 0 bit anything else doesnt fit so throw out the frame and wait for sync
    // the windows are wide on purpose since the tag clock drifts and we only check the tone once per loop
    if (!one && (width < 93 || width > 226)) {
        d->synced = false;
        ++d->rejected;
        return;
    }
    // shift the new bit in on the right
    d->word = (d->word << 1) | (unsigned)one;

    // got all 32 bits top 16 are the id bottom 16 are the crc the tag sent
    // word >> 16 gives the top half and casting to uint16_t keeps just the bottom half
    if (++d->bits == 32) {
        uint16_t id = (uint16_t)(d->word >> 16);
        // redo the crc ourselves if it matches we trust the id and the screen shows LAST ID ... CRC OK
        if (id_crc(id) == (uint16_t)d->word) { d->id = id; ++d->frames; }
        else ++d->rejected;
        // either way wait for the next sync (the tag repeats the id over and over)
        d->synced = false;
    }
}
#endif
