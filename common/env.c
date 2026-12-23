#include "env.h"
#include <string.h>

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static uint16_t get16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

uint16_t crc16(const uint8_t *p, size_t n) {
    uint16_t c = 0xffff;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = (uint16_t)((c >> 1) ^ ((c & 1) ? 0xa001 : 0));
    }
    return c;
}
uint8_t crc8(const uint8_t *p, size_t n) {
    uint8_t c = 0xff;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = (uint8_t)((c << 1) ^ ((c & 128) ? 0x31 : 0));
    }
    return c;
}
bool aht_decode(const uint8_t r[7], int16_t *t, uint16_t *rh) {
    if ((r[0] & 0x88) != 8 || crc8(r, 6) != r[6])
        return false;
    uint32_t h = ((uint32_t)r[1] << 12) | ((uint32_t)r[2] << 4) | (r[3] >> 4);
    uint32_t a = ((uint32_t)(r[3] & 15) << 16) | ((uint32_t)r[4] << 8) | r[5];
    *rh = (uint16_t)((h * 1000u + 524288u) >> 20);
    *t = (int16_t)((int)((a * 2000u + 524288u) >> 20) - 500);
    return true;
}
// Validity and last known value are separate. Never mark a new sensor valid on failure.
void sample_result(Sample *s, uint8_t bit, bool ok) {
    uint8_t *count = bit == ENV_TEMP_OK ? &s->temp_fail : &s->air_fail;
    if (ok) {
        *count = 0;
        s->valid |= bit;
        return;
    }
    if (*count < 255)
        ++*count;
    if (*count >= 3)
        s->valid &= (uint8_t)~bit;
}
void pack_sample(const Sample *s, Frame *f) {
    f->type = ENV_SAMPLE;
    f->len = ENV_DATA;
    put16(f->data, (uint16_t)s->temp10);
    put16(f->data + 2, s->rh10);
    for (int i = 0; i < 4; i++)
        put16(f->data + 4 + i * 2, s->pm[i]);
    f->data[12] = s->valid;
    f->data[13] = s->temp_fail;
    f->data[14] = s->air_fail;
    f->data[15] = s->page;
}
bool unpack_sample(const Frame *f, Sample *s) {
    if (f->type != ENV_SAMPLE || f->len != ENV_DATA || f->data[15] > 2)
        return false;
    s->temp10 = (int16_t)get16(f->data);
    s->rh10 = get16(f->data + 2);
    for (int i = 0; i < 4; i++)
        s->pm[i] = get16(f->data + 4 + 2 * i);
    s->valid = f->data[12];
    s->temp_fail = f->data[13];
    s->air_fail = f->data[14];
    s->page = f->data[15];
    return true;
}
size_t encode(const Frame *f, uint8_t *dst) {
    if (f->len > ENV_MAX)
        return 0;
    dst[0] = 0xaa;
    dst[1] = 0x55;
    dst[2] = f->type;
    dst[3] = f->len;
    put16(dst + 4, f->seq);
    memcpy(dst + 6, f->data, f->len);
    put16(dst + 6 + f->len, crc16(dst, 6 + f->len));
    return f->len + ENV_OVERHEAD;
}
// Reject impossible type/length pairs early. A bad candidate may contain a new header.
bool feed(Parser *p, uint8_t byte, Frame *f) {
    uint8_t *b = p->buf;
    b[p->used++] = byte;
    while (p->used) {
        if (b[0] == 0xaa && (p->used < 2 || b[1] == 0x55)) {
            if (p->used < 4)
                return false;
            if ((b[2] == ENV_SAMPLE && b[3] == ENV_DATA) ||
                ((b[2] == ENV_PAGE || b[2] == ENV_ACK) && b[3] == 1)) {
                size_t n = ENV_OVERHEAD + b[3];
                if (p->used < n)
                    return false;
                if (crc16(b, n - 2) == get16(b + n - 2)) {
                    f->type = b[2];
                    f->len = b[3];
                    f->seq = get16(b + 4);
                    memcpy(f->data, b + 6, f->len);
                    p->used -= n;
                    memmove(b, b + n, p->used);
                    return true;
                }
            }
        }
        --p->used;
        memmove(b, b + 1, p->used);
    }
    return false;
}
void mb_request(uint8_t id, uint16_t reg, uint8_t tx[8]) {
    tx[0] = id;
    tx[1] = 3;
    tx[2] = (uint8_t)(reg >> 8);
    tx[3] = (uint8_t)reg;
    tx[4] = 0;
    tx[5] = 4;
    put16(tx + 6, crc16(tx, 6));
}
MbStatus mb_read(uint8_t id, const uint8_t *b, size_t n, uint16_t out[4], uint8_t *exception) {
    *exception = 0;
    if (!n)
        return MB_TIMEOUT;
    if (n != 5 && n != 13)
        return MB_FORMAT;
    if (crc16(b, n - 2) != get16(b + n - 2))
        return MB_CRC;
    if (b[0] != id)
        return MB_ADDRESS;
    if (n == 5 && b[1] == 0x83) {
        *exception = b[2];
        return MB_EXCEPTION;
    }
    if (n != 13 || b[1] != 3 || b[2] != 8)
        return MB_FORMAT;
    for (int i = 0; i < 4; i++)
        out[i] = (uint16_t)((b[3 + i * 2] << 8) | b[4 + i * 2]);
    return MB_OK;
}
