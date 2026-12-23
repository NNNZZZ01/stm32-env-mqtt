#include "board.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct {
    Sample value;
    uint8_t mb_error, exception;
} State;
static State live;
static SemaphoreHandle_t lock;
static QueueHandle_t pages, replies;
static State snapshot(void) {
    xSemaphoreTake(lock, portMAX_DELAY);
    State copy = live;
    xSemaphoreGive(lock);
    return copy;
}
static void climate(void *arg) {
    (void)arg;
    TickType_t tick = xTaskGetTickCount();
    for (;;) {
        int16_t temp;
        uint16_t rh;
        bool ok = aht_read(&temp, &rh);
        xSemaphoreTake(lock, portMAX_DELAY);
        if (ok) {
            live.value.temp10 = temp;
            live.value.rh10 = rh;
        }
        sample_result(&live.value, ENV_TEMP_OK, ok);
        xSemaphoreGive(lock);
        vTaskDelayUntil(&tick, EVERY_MS(5000));
    }
}
static void dust(void *arg) {
    (void)arg;
    TickType_t tick = xTaskGetTickCount();
    for (;;) {
        uint16_t pm[4];
        uint8_t ex;
        MbStatus status = air_read(pm, &ex);
        xSemaphoreTake(lock, portMAX_DELAY);
        live.mb_error = (uint8_t)status;
        live.exception = ex;
        if (status == MB_OK)
            memcpy(live.value.pm, pm, sizeof pm);
        sample_result(&live.value, ENV_AIR_OK, status == MB_OK);
        xSemaphoreGive(lock);
        vTaskDelayUntil(&tick, EVERY_MS(5000));
    }
}
static void transmit(const Frame *frame) {
    uint8_t bytes[ENV_MAX + ENV_OVERHEAD];
    size_t n = encode(frame, bytes);
    for (size_t i = 0; i < n; i++) {
        while (!(USART2->SR & USART_SR_TXE)) {
        }
        USART_SendData(USART2, bytes[i]);
    }
}
// One producer (ISR), one consumer (link task). The ISR never calls the scheduler.
static volatile uint8_t fifo[128];
static volatile unsigned head, tail;
static volatile uint32_t dropped;
void USART2_IRQHandler(void);
void USART2_IRQHandler(void) {
    uint32_t sr = USART2->SR;
    uint8_t data = (uint8_t)USART2->DR;
    unsigned next = (head + 1u) % sizeof fifo;
    if ((sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE)) || next == tail) {
        ++dropped;
        return;
    }
    fifo[head] = data;
    head = next;
}
static void serial(void *arg) {
    NVIC_SetPriority(USART2_IRQn, 6);
    NVIC_EnableIRQ(USART2_IRQn);
    USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);
    (void)arg;
    Parser parser = {.used = 0};
    Frame in, ack;
    uint16_t counter = 0;
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        while (tail != head) {
            uint8_t b = fifo[tail];
            tail = (tail + 1u) % sizeof fifo;
            if (feed(&parser, b, &in) && in.type == ENV_PAGE && in.data[0] < 3)
                xQueueSend(pages, &in, 0);
        }
        if (xQueueReceive(replies, &ack, 0) == pdTRUE)
            transmit(&ack);
        TickType_t now = xTaskGetTickCount();
        if (now - last >= EVERY_MS(1000)) {
            last = now;
            State state = snapshot();
            Frame frame = {.seq = ++counter};
            pack_sample(&state.value, &frame);
            transmit(&frame);
        }
        vTaskDelay(EVERY_MS(1));
    }
}
#define ROW(i, ...) (void)snprintf(lines[i], sizeof lines[i], __VA_ARGS__)
static void display(void *arg) {
    (void)arg;
    panel_init();
    char events[7][17] = {{0}};
    uint8_t page = 0, pressed = 0;
    unsigned prior = ~0u;
    for (;;) {
        Frame cmd;
        bool remote = xQueueReceive(pages, &cmd, 0) == pdTRUE;
        bool key = GPIO_ReadInputDataBit(GPIOA, GPIO_Pin_0) != 0;
        if (remote)
            page = cmd.data[0];
        else if (key && pressed == 1)
            page = (uint8_t)((page + 1) % 3);
        if (!key)
            pressed = 0;
        else if (pressed < 2)
            ++pressed;
        xSemaphoreTake(lock, portMAX_DELAY);
        live.value.page = page;
        xSemaphoreGive(lock);
        State state = snapshot();
        Sample s = state.value;
        unsigned sec = (unsigned)(xTaskGetTickCount() / configTICK_RATE_HZ);
        unsigned status =
            (unsigned)s.valid | ((unsigned)state.mb_error << 8) | ((unsigned)page << 16);
        if (status != prior) {
            memmove(events + 1, events, sizeof events - sizeof events[0]);
            (void)snprintf(events[0], 17, "%06u V%u E%u P%u", sec % 1000000u, s.valid,
                           state.mb_error, page);
            prior = status;
        }
        char lines[10][24] = {{0}};
        if (page == 0) {
            ROW(0, "01 LIVE");
            if (s.valid & ENV_TEMP_OK) {
                int t = abs(s.temp10);
                ROW(1, "TEMP %s%d.%d C", s.temp10 < 0 ? "-" : "", t / 10, t % 10);
                ROW(2, "RH   %u.%u", s.rh10 / 10, s.rh10 % 10);
            } else
                ROW(1, "AHT20 INVALID");
            if (s.valid & ENV_AIR_OK) {
                ROW(4, "PM1  %u", s.pm[0]);
                ROW(5, "PM25 %u", s.pm[1]);
                ROW(6, "PM10 %u", s.pm[2]);
                ROW(7, "AQI  %u", s.pm[3]);
            } else
                ROW(4, "METER INVALID");
            if (s.temp_fail || s.air_fail)
                ROW(9, "CHECK STATUS");
        } else if (page == 1) {
            ROW(0, "02 STATUS");
            ROW(1, "UP %u S", sec);
            ROW(2, "VALID %u", s.valid);
            ROW(3, "AHT FAIL %u", s.temp_fail);
            ROW(4, "AIR FAIL %u", s.air_fail);
            ROW(5, "MB ERR %u", state.mb_error);
            ROW(6, "EX CODE %u", state.exception);
            ROW(7, "RX DROP %lu", (unsigned long)dropped);
        } else {
            ROW(0, "03 EVENT LOG");
            for (unsigned i = 0; i < 7; i++)
                ROW(i + 1, "%s", events[i]);
        }
        for (unsigned i = 0; i < 10; i++)
            panel_row(i, lines[i]);
        if (remote) {
            cmd.type = ENV_ACK;
            xQueueSend(replies, &cmd, 0);
        }
        vTaskDelay(EVERY_MS(50));
    }
}
static void start_task(TaskFunction_t fn, const char *name, uint16_t words, UBaseType_t priority) {
    if (xTaskCreate(fn, name, words, NULL, priority, NULL) != pdPASS) {
        configASSERT(0);
        for (;;) {
        }
    }
}
void station_start(void) {
    lock = xSemaphoreCreateMutex();
    pages = xQueueCreate(8, sizeof(Frame));
    replies = xQueueCreate(8, sizeof(Frame));
    configASSERT(lock && pages && replies);
    start_task(climate, "aht", 512, 2);
    start_task(dust, "pm", 512, 2);
    start_task(display, "lcd", 1024, 1);
    start_task(serial, "link", 512, 3);
}
