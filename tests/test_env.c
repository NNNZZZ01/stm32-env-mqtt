#include "env.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned checks;
#define CHECK(expr)                                                                                \
    do {                                                                                           \
        assert(expr);                                                                              \
        ++checks;                                                                                  \
    } while (0)

static void sensors(void) {
    CHECK(crc16((const uint8_t *)"123456789", 9) == 0x4b37);
    CHECK(crc8((const uint8_t *)"123456789", 9) == 0xf7);
    // 20-bit humidity 0x80000 = 50%, temperature 0x60000 = 25 C.
    uint8_t raw[7] = {0x08, 0x80, 0, 6, 0, 0, 0};
    int16_t temp = 0;
    uint16_t rh = 0;
    raw[6] = crc8(raw, 6);
    CHECK(aht_decode(raw, &temp, &rh) && temp == 250 && rh == 500);
    raw[6] ^= 1;
    CHECK(!aht_decode(raw, &temp, &rh));
    raw[0] = 0x88;
    raw[6] = crc8(raw, 6);
    CHECK(!aht_decode(raw, &temp, &rh));
    raw[0] = 0;
    raw[6] = crc8(raw, 6);
    CHECK(!aht_decode(raw, &temp, &rh));
    Sample s = {.temp10 = -45};
    sample_result(&s, ENV_TEMP_OK, false);
    CHECK(!s.valid);
    sample_result(&s, ENV_TEMP_OK, true);
    sample_result(&s, ENV_AIR_OK, true);
    CHECK(s.valid == 3 && s.temp_fail == 0);
    for (int i = 0; i < 2; i++)
        sample_result(&s, ENV_TEMP_OK, false);
    CHECK(s.valid == 3 && s.temp_fail == 2);
    sample_result(&s, ENV_TEMP_OK, false);
    CHECK(s.valid == ENV_AIR_OK && s.temp10 == -45);
    for (int i = 0; i < 300; i++)
        sample_result(&s, ENV_TEMP_OK, false);
    CHECK(s.temp_fail == 255 && s.air_fail == 0);
    sample_result(&s, ENV_TEMP_OK, true);
    CHECK(s.valid == 3 && s.temp_fail == 0);
}
static void finish(uint8_t *b, size_t n) {
    uint16_t c = crc16(b, n - 2);
    b[n - 2] = (uint8_t)c;
    b[n - 1] = (uint8_t)(c >> 8);
}
static void meter(void) {
    uint8_t tx[8];
    mb_request(1, 0, tx);
    const uint8_t expected[] = {1, 3, 0, 0, 0, 4, 0x44, 0x09};
    CHECK(!memcmp(tx, expected, sizeof tx));
    uint8_t reply[13] = {1, 3, 8, 0, 12, 0, 26, 0, 44, 1, 0, 0, 0};
    uint16_t pm[4];
    uint8_t ex;
    finish(reply, 13);
    CHECK(mb_read(1, reply, 13, pm, &ex) == MB_OK);
    CHECK(pm[0] == 12 && pm[1] == 26 && pm[2] == 44 && pm[3] == 256);
    CHECK(mb_read(1, reply, 0, pm, &ex) == MB_TIMEOUT);
    CHECK(mb_read(1, reply, 12, pm, &ex) == MB_FORMAT);
    CHECK(mb_read(2, reply, 13, pm, &ex) == MB_ADDRESS);
    reply[3] ^= 1;
    CHECK(mb_read(1, reply, 13, pm, &ex) == MB_CRC && pm[0] == 12);
    reply[2] = 7;
    finish(reply, 13);
    CHECK(mb_read(1, reply, 13, pm, &ex) == MB_FORMAT);
    uint8_t err[5] = {1, 0x83, 2};
    finish(err, 5);
    CHECK(mb_read(1, err, 5, pm, &ex) == MB_EXCEPTION && ex == 2);
}
static int push(Parser *p, const uint8_t *b, size_t n, Frame *out) {
    int count = 0;
    for (size_t i = 0; i < n; i++)
        count += feed(p, b[i], out);
    return count;
}
static void link_test(void) {
    Sample s = {.temp10 = -33, .rh10 = 651, .pm = {1, 7, 29, 310}, .valid = 3, .page = 2}, copy;
    Parser p = {0};
    Frame f = {.seq = 65535}, out = {0};
    uint8_t b[ENV_MAX + ENV_OVERHEAD];
    pack_sample(&s, &f);
    size_t n = encode(&f, b);
    CHECK(n == 24);
    uint8_t noise[] = {0x00, 0x55, 0xaa, 0x55, 1, 255, 0xaa};
    CHECK(!push(&p, noise, sizeof noise, &out));
    CHECK(!push(&p, b, 10, &out));
    CHECK(push(&p, b + 10, n - 10, &out) == 1);
    CHECK(out.seq == 65535 && unpack_sample(&out, &copy));
    CHECK(copy.temp10 == -33 && copy.rh10 == 651 && copy.pm[3] == 310 && copy.page == 2);
    b[12] ^= 1;
    CHECK(!push(&p, b, n, &out));
    b[12] ^= 1;
    CHECK(!push(&p, b, n / 2, &out));
    CHECK(push(&p, b, n, &out) == 1);
    CHECK(push(&p, b, n, &out) == 1);
    f.type = ENV_PAGE;
    f.len = 1;
    f.data[0] = 2;
    f.seq = 37;
    n = encode(&f, b);
    CHECK(n == 9 && push(&p, b, n, &out) == 1 && out.type == ENV_PAGE &&
          !unpack_sample(&out, &copy));
    f.type = ENV_ACK;
    encode(&f, b);
    CHECK(push(&p, b, n, &out) == 1 && out.type == ENV_ACK && out.seq == 37 && out.data[0] == 2);
    f.len = ENV_MAX + 1;
    CHECK(!encode(&f, b));
}
int main(void) {
    sensors();
    meter();
    link_test();
    printf("PASS: %u checks (AHT20, state, Modbus RTU, UART)\n", checks);
    return 0;
}
