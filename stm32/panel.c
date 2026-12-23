#include "board.h"
#include <string.h>
// ST7735, portrait, RGB565. One 128x16 strip in RAM instead of a full frame.
#define CS GPIO_Pin_4
#define DC GPIO_Pin_0
#define RST GPIO_Pin_1
static SemaphoreHandle_t spi;
static char cache[10][17];
static uint16_t strip[128 * 16];
static const char glyphs[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.-:/";
static const uint8_t font[][7] = {
    {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},      {14, 17, 1, 2, 4, 8, 31},
    {30, 1, 1, 14, 1, 1, 30},     {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},
    {14, 16, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14},
    {14, 17, 17, 15, 1, 1, 14},   {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30},
    {15, 16, 16, 16, 16, 16, 15}, {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31},
    {31, 16, 16, 30, 16, 16, 16}, {15, 16, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17},
    {14, 4, 4, 4, 4, 4, 14},      {7, 2, 2, 2, 2, 18, 12},      {17, 18, 20, 24, 20, 18, 17},
    {16, 16, 16, 16, 16, 16, 31}, {17, 27, 21, 21, 17, 17, 17}, {17, 25, 25, 21, 19, 19, 17},
    {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13},
    {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},
    {17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10},
    {17, 17, 10, 4, 10, 17, 17},  {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},
    {0, 0, 0, 0, 0, 6, 6},        {0, 0, 0, 14, 0, 0, 0},       {0, 6, 6, 0, 6, 6, 0},
    {1, 1, 2, 4, 8, 16, 16}};
static void byte(uint8_t b) {
    while (!(SPI1->SR & SPI_SR_TXE)) {
    }
    *(__IO uint8_t *)&SPI1->DR = b;
}
static void flush(void) {
    while (SPI1->SR & SPI_SR_BSY) {
    }
}
static void cmd(uint8_t c) {
    flush();
    GPIO_ResetBits(GPIOB, DC);
    byte(c);
    flush();
    GPIO_SetBits(GPIOB, DC);
}
void panel_init(void) {
    spi = xSemaphoreCreateMutex();
    configASSERT(spi);
    alt(GPIOA, 5, GPIO_AF_SPI1, false);
    alt(GPIOA, 7, GPIO_AF_SPI1, false);
    output(GPIOA, CS);
    GPIO_SetBits(GPIOA, CS);
    output(GPIOB, DC | RST);
    SPI_InitTypeDef c;
    SPI_StructInit(&c);
    c.SPI_Mode = SPI_Mode_Master;
    c.SPI_Direction = SPI_Direction_1Line_Tx;
    c.SPI_NSS = SPI_NSS_Soft;
    c.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_2;
    SPI_Init(SPI1, &c);
    SPI_Cmd(SPI1, ENABLE);
    GPIO_ResetBits(GPIOB, RST);
    vTaskDelay(EVERY_MS(20));
    GPIO_SetBits(GPIOB, RST);
    vTaskDelay(EVERY_MS(120));
    GPIO_ResetBits(GPIOA, CS);
    cmd(0x11);
    vTaskDelay(EVERY_MS(130));
    cmd(0x3a);
    byte(5);
    cmd(0x36);
    byte(0x08);
    cmd(0x29);
    flush();
    GPIO_SetBits(GPIOA, CS);
    memset(cache, 0xff, sizeof cache);
}
static void range(uint8_t c, uint16_t a, uint16_t b) {
    cmd(c);
    byte((uint8_t)(a >> 8));
    byte((uint8_t)a);
    byte((uint8_t)(b >> 8));
    byte((uint8_t)b);
}
void panel_row(unsigned row, const char *text) {
    if (row >= 10 || !strncmp(cache[row], text, 16))
        return;
    strncpy(cache[row], text, 16);
    cache[row][16] = 0;
    memset(strip, 0, sizeof strip);
    for (unsigned i = 0; i < 16 && text[i]; i++) {
        const char *g = strchr(glyphs, text[i]);
        if (!g)
            continue;
        for (unsigned y = 0; y < 14; y++)
            for (unsigned x = 0; x < 5; x++)
                if (font[g - glyphs][y / 2] & (16u >> x))
                    strip[(y + 1) * 128 + i * 8 + x + 1] = row == 0 ? 0x07ff : 0xffff;
    }
    xSemaphoreTake(spi, portMAX_DELAY);
    GPIO_ResetBits(GPIOA, CS);
    range(0x2a, PANEL_X, PANEL_X + 127);
    range(0x2b, (uint16_t)(PANEL_Y + row * 16), (uint16_t)(PANEL_Y + row * 16 + 15));
    cmd(0x2c);
    for (unsigned i = 0; i < 128 * 16; i++) {
        byte((uint8_t)(strip[i] >> 8));
        byte((uint8_t)strip[i]);
    }
    flush();
    GPIO_SetBits(GPIOA, CS);
    xSemaphoreGive(spi);
}
