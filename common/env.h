#ifndef ENV_H
#define ENV_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { ENV_SAMPLE = 1, ENV_PAGE = 2, ENV_ACK = 3, ENV_MAX = 24, ENV_DATA = 16, ENV_OVERHEAD = 8 };
enum { ENV_TEMP_OK = 1, ENV_AIR_OK = 2 };
typedef struct {
    int16_t temp10;
    uint16_t rh10, pm[4];
    uint8_t valid, temp_fail, air_fail, page;
} Sample;
typedef struct {
    uint8_t type, len;
    uint16_t seq;
    uint8_t data[ENV_MAX];
} Frame;
typedef struct {
    uint8_t buf[ENV_MAX + ENV_OVERHEAD];
    size_t used;
} Parser;
typedef enum { MB_OK, MB_TIMEOUT, MB_ADDRESS, MB_FORMAT, MB_CRC, MB_EXCEPTION } MbStatus;
uint16_t crc16(const uint8_t *p, size_t n);
uint8_t crc8(const uint8_t *p, size_t n);
bool aht_decode(const uint8_t raw[7], int16_t *t, uint16_t *rh);
void sample_result(Sample *s, uint8_t bit, bool ok);
void pack_sample(const Sample *s, Frame *f);
bool unpack_sample(const Frame *f, Sample *s);
size_t encode(const Frame *f, uint8_t *dst);
bool feed(Parser *p, uint8_t byte, Frame *f);
void mb_request(uint8_t id, uint16_t reg, uint8_t tx[8]);
MbStatus mb_read(uint8_t id, const uint8_t *buf, size_t n, uint16_t out[4], uint8_t *exception);
#endif
