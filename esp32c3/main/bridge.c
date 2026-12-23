#include <stdio.h>
#include <string.h>
#include "env.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "mqtt_client.h"
#include "nvs_flash.h"

#define TOPIC "env/" CONFIG_STATION_ID "/"
#define PORT UART_NUM_1
#define ONLINE BIT0
#define HAS_IP BIT1
static const char *tag = "bridge";
static esp_mqtt_client_handle_t client;
static EventGroupHandle_t flags;
static QueueHandle_t commands;
static uint16_t next_seq;

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT) {
        xEventGroupSetBits(flags, HAS_IP);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED || id == WIFI_EVENT_STA_START) {
        xEventGroupClearBits(flags, HAS_IP | ONLINE);
        esp_wifi_connect();
    }
}

static void send_msg(const char *topic, const char *msg, bool retain) {
    if (esp_mqtt_client_enqueue(client, topic, msg, 0, 1, retain, true) < 0)
        ESP_LOGW(tag, "outbox full or enqueue failed: %s", topic);
}

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    esp_mqtt_event_handle_t e = data;
    switch (id) {
    case MQTT_EVENT_CONNECTED:
        if (esp_mqtt_client_subscribe(client, TOPIC "cmd", 1) < 0)
            ESP_LOGW(tag, "subscribe failed");
        send_msg(TOPIC "status", "online", true);
        xEventGroupSetBits(flags, ONLINE);
        break;
    case MQTT_EVENT_DISCONNECTED:
        xEventGroupClearBits(flags, ONLINE);
        break;
    case MQTT_EVENT_DATA:
        // Only an idempotent page selection is admitted. Ignore retained or fragmented commands.
        if (e->retain || e->current_data_offset || e->data_len != 6 || e->total_data_len != 6 ||
            e->topic_len != sizeof(TOPIC "cmd") - 1 ||
            memcmp(e->topic, TOPIC "cmd", sizeof(TOPIC "cmd") - 1) || memcmp(e->data, "PAGE ", 5) ||
            e->data[5] < '0' || e->data[5] > '2')
            break;
        uint8_t page = (uint8_t)(e->data[5] - '0');
        if (xQueueSend(commands, &page, 0) != pdTRUE)
            ESP_LOGW(tag, "command queue full");
        break;
    default:
        break;
    }
}

static void report(const Sample *s, uint16_t seq) {
    char text[240];
    int n = snprintf(text, sizeof text,
                     "{\"seq\":%u,\"temp10\":%d,\"rh10\":%u,\"pm1\":%u,\"pm25\":%u,\"pm10\":%u,"
                     "\"aqi\":%u,\"valid\":%u,\"temp_fail\":%u,\"air_fail\":%u,\"page\":%u}",
                     seq, s->temp10, s->rh10, s->pm[0], s->pm[1], s->pm[2], s->pm[3], s->valid,
                     s->temp_fail, s->air_fail, s->page);
    if (n > 0 && (size_t)n < sizeof text)
        send_msg(TOPIC "telemetry", text, false);
}

static void bridge(void) {
    Parser parser = {0};
    Frame f;
    Sample last = {0};
    int64_t received = 0;
    uint16_t sample_seq = 0, published_seq = 0;
    bool prior_net = false, prior_link = false, have = false;
    for (;;) {
        uint8_t bytes[96];
        int n = uart_read_bytes(PORT, bytes, sizeof bytes, pdMS_TO_TICKS(50));
        int64_t now = esp_timer_get_time();
        bool online = (xEventGroupGetBits(flags) & ONLINE) != 0;
        bool changed = false;
        for (int i = 0; i < n; i++) {
            if (!feed(&parser, bytes[i], &f))
                continue;
            if (unpack_sample(&f, &last)) {
                sample_seq = f.seq;
                received = now;
                have = true;
                changed = true;
            } else if (f.type == ENV_ACK && online) {
                char ack[48];
                snprintf(ack, sizeof ack, "{\"seq\":%u,\"page\":%u}", f.seq, f.data[0]);
                send_msg(TOPIC "ack", ack, false);
            }
        }
        bool link = have && now - received < 5000000;
        // Heartbeat every second, publish telemetry every fifth heartbeat.
        if (online) {
            if (!prior_net || prior_link != link)
                send_msg(TOPIC "link", link ? "online" : "offline", true);
            if (link && (!prior_net || !prior_link ||
                         (changed && (uint16_t)(sample_seq - published_seq) >= 5))) {
                report(&last, sample_seq);
                published_seq = sample_seq;
            }
            uint8_t page;
            if (xQueueReceive(commands, &page, 0) == pdTRUE) {
                Frame cmd = {.type = ENV_PAGE, .len = 1, .seq = ++next_seq, .data = {page}};
                uint8_t wire[ENV_MAX + ENV_OVERHEAD];
                size_t used = encode(&cmd, wire);
                uart_write_bytes(PORT, wire, used);
            }
        }
        prior_net = online;
        prior_link = link;
    }
}

void app_main(void) {
    if (!strlen(CONFIG_STATION_SSID) || !strlen(CONFIG_STATION_BROKER)) {
        ESP_LOGW(tag, "Configure Environment station in idf.py menuconfig first");
        return;
    }
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    flags = xEventGroupCreate();
    commands = xQueueCreate(8, sizeof(uint8_t));
    if (!flags || !commands)
        abort();
    uart_config_t uart = {.baud_rate = 115200,
                          .data_bits = UART_DATA_8_BITS,
                          .parity = UART_PARITY_DISABLE,
                          .stop_bits = UART_STOP_BITS_1,
                          .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                          .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(PORT, 2048, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &uart));
    ESP_ERROR_CHECK(uart_set_pin(PORT, 7, 6, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    wifi_config_t wifi = {
        .sta = {.ssid = CONFIG_STATION_SSID, .password = CONFIG_STATION_PASSWORD}};
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
    xEventGroupWaitBits(flags, HAS_IP, pdFALSE, pdTRUE, portMAX_DELAY);
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = CONFIG_STATION_BROKER,
        .credentials.client_id = CONFIG_STATION_ID,
        .credentials.username = CONFIG_STATION_MQTT_USER[0] ? CONFIG_STATION_MQTT_USER : NULL,
        .credentials.authentication.password =
            CONFIG_STATION_MQTT_PASS[0] ? CONFIG_STATION_MQTT_PASS : NULL,
        .session.last_will = {.topic = TOPIC "status", .msg = "offline", .qos = 1, .retain = 1},
        .network.reconnect_timeout_ms = 3000,
        .outbox.limit = 8192};
    client = esp_mqtt_client_init(&cfg);
    if (!client)
        abort();
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event, NULL));
    ESP_ERROR_CHECK(esp_mqtt_client_start(client));
    bridge();
}
