/* 接入MQTT服务
    每 10 秒上报一次 JSON 数据，并支持 Wi-Fi 和 MQTT 自动重连。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"

#include "mqtt_client.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "station_config.h"

/* ================= 运行参数 ================= */











#define WIFI_RETRY_DELAY_MS 5000
#define MQTT_REPORT_MS     10000

#define LED_GPIO        GPIO_NUM_7
#define BUTTON_GPIO     GPIO_NUM_6
#define I2C_SDA_GPIO    GPIO_NUM_4
#define I2C_SCL_GPIO    GPIO_NUM_5

#define SHT30_ADDRESS   0x44
#define OLED_ADDRESS    0x3C

#define DEFAULT_THRESHOLD 25
#define MIN_THRESHOLD     15
#define MAX_THRESHOLD     35

#define BUTTON_DEBOUNCE_MS 30
#define BUTTON_LONG_MS    2000
#define SAMPLE_INTERVAL_MS 2000
#define LED_BLINK_MS       250

#define WIFI_READY_BIT BIT0
#define TIME_SYNCED_BIT BIT1
#define MQTT_READY_BIT BIT2

/* ================= 全局变量 ================= */

static const char *TAG = "STATION";
static const char *WIFI_TAG = "WIFI";
static const char *TIME_TAG = "TIME";
static const char *MQTT_TAG = "MQTT";

static uint8_t screen[128 * 8];

static TaskHandle_t wifi_task_handle = NULL;
static EventGroupHandle_t station_events = NULL;

static esp_mqtt_client_handle_t mqtt_client = NULL;

/* 只由串行执行的 IP 事件回调访问 */
static bool mqtt_started = false;

/* ================= MQTT ================= */

static void mqtt_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data
)
{
    (void)arg;
    (void)event_base;

    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        xEventGroupSetBits(
            station_events,
            MQTT_READY_BIT
        );

        ESP_LOGI(
            MQTT_TAG,
            "Connected to broker; topic: %s",
            MQTT_TOPIC
        );
        break;

    case MQTT_EVENT_DISCONNECTED:
        xEventGroupClearBits(
            station_events,
            MQTT_READY_BIT
        );

        ESP_LOGW(
            MQTT_TAG,
            "Disconnected; automatic reconnect enabled"
        );
        break;

    case MQTT_EVENT_PUBLISHED:
        /*
         * QoS 1：
         * 这里表示服务端已确认接收该条消息。
         */
        ESP_LOGI(
            MQTT_TAG,
            "Broker acknowledged message, id=%d",
            event->msg_id
        );
        break;

    case MQTT_EVENT_ERROR:
        ESP_LOGW(
            MQTT_TAG,
            "Connection error; check broker, "
            "network and credentials"
        );
        break;

    default:
        break;
    }
}

static void mqtt_init(void)
{
    esp_mqtt_client_config_t config = {
        .broker.address.uri = MQTT_URI,

        .credentials.username = MQTT_USERNAME,
        .credentials.authentication.password =
            MQTT_PASSWORD,

        .session.keepalive = 60,

        .network.disable_auto_reconnect = false,
        .network.reconnect_timeout_ms = 5000,
        .network.timeout_ms = 5000,

        /*
         * 限制等待确认的消息队列，避免异常网络下
         * 持续占用内存。
         */
        .outbox.limit = 4096
    };

    mqtt_client = esp_mqtt_client_init(&config);

    ESP_ERROR_CHECK(
        mqtt_client != NULL ? ESP_OK : ESP_ERR_NO_MEM
    );

    ESP_ERROR_CHECK(
        esp_mqtt_client_register_event(
            mqtt_client,
            ESP_EVENT_ANY_ID,
            mqtt_event_handler,
            NULL
        )
    );
}

/*
 * 每次调用上报当前状态。
 * 使用发送队列，网络发送由 MQTT 后台任务处理。
 */
static void mqtt_report(
    float temperature,
    float humidity,
    int threshold,
    bool alarm_active,
    bool sensor_ok
)
{
    EventBits_t status =
        xEventGroupGetBits(station_events);

    const EventBits_t required =
        WIFI_READY_BIT | MQTT_READY_BIT;

    if ((status & required) != required) {
        ESP_LOGI(
            MQTT_TAG,
            "Report skipped: network or broker offline"
        );
        return;
    }

    char temperature_json[24];
    char humidity_json[24];

    if (sensor_ok) {
        snprintf(
            temperature_json,
            sizeof(temperature_json),
            "%.1f",
            temperature
        );

        snprintf(
            humidity_json,
            sizeof(humidity_json),
            "%.1f",
            humidity
        );
    } else {
        /*
         * 读取失败时用 null，
         * 避免把上次读数当成本次正常数据。
         */
        snprintf(
            temperature_json,
            sizeof(temperature_json),
            "null"
        );

        snprintf(
            humidity_json,
            sizeof(humidity_json),
            "null"
        );
    }

    char time_json[48];

    if (status & TIME_SYNCED_BIT) {
        time_t now;
        struct tm local_time;
        char timestamp[32];

        time(&now);
        localtime_r(&now, &local_time);

        strftime(
            timestamp,
            sizeof(timestamp),
            "%Y-%m-%dT%H:%M:%S",
            &local_time
        );

        snprintf(
            time_json,
            sizeof(time_json),
            "\"%s+08:00\"",
            timestamp
        );
    } else {
        snprintf(
            time_json,
            sizeof(time_json),
            "null"
        );
    }

    char payload[320];

    int length = snprintf(
        payload,
        sizeof(payload),
        "{\"temperature\":%s,"
        "\"humidity\":%s,"
        "\"threshold\":%d,"
        "\"alarm\":%s,"
        "\"sensor_ok\":%s,"
        "\"time\":%s}",
        temperature_json,
        humidity_json,
        threshold,
        alarm_active ? "true" : "false",
        sensor_ok ? "true" : "false",
        time_json
    );

    if (
        length < 0 ||
        (size_t)length >= sizeof(payload)
    ) {
        ESP_LOGW(MQTT_TAG, "Report too large");
        return;
    }

    /*
     * QoS 1，retain=0。
     * 不主动积累断网期间的周期数据。
     * 已入队但尚未确认的消息可由客户端自动重传。
     */
    int message_id = esp_mqtt_client_enqueue(
        mqtt_client,
        MQTT_TOPIC,
        payload,
        length,
        1,
        0,
        false
    );

    if (message_id >= 0) {
        ESP_LOGI(
            MQTT_TAG,
            "Report queued, id=%d: %s",
            message_id,
            payload
        );
    } else {
        ESP_LOGW(
            MQTT_TAG,
            "Report enqueue failed, result=%d",
            message_id
        );
    }
}

/* ================= 网络时间 ================= */

static void time_sync_callback(struct timeval *tv)
{
    xEventGroupSetBits(
        station_events,
        TIME_SYNCED_BIT
    );

    time_t seconds = tv->tv_sec;
    struct tm local_time;
    char text[32];

    localtime_r(&seconds, &local_time);

    strftime(
        text,
        sizeof(text),
        "%Y-%m-%d %H:%M:%S",
        &local_time
    );

    ESP_LOGI(
        TIME_TAG,
        "Time synchronized, Beijing: %s",
        text
    );
}

static void network_time_init(void)
{
    ESP_ERROR_CHECK(
        setenv("TZ", "CST-8", 1) == 0
            ? ESP_OK
            : ESP_FAIL
    );

    tzset();

    esp_sntp_config_t config =
        ESP_NETIF_SNTP_DEFAULT_CONFIG(NTP_SERVER);

    config.start = false;
    config.sync_cb = time_sync_callback;

    ESP_ERROR_CHECK(
        esp_netif_sntp_init(&config)
    );
}

/* ================= Wi-Fi ================= */

static void wifi_connect_task(void *arg)
{
    (void)arg;

    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        vTaskDelay(
            pdMS_TO_TICKS(WIFI_RETRY_DELAY_MS)
        );

        ulTaskNotifyTake(pdTRUE, 0);

        ESP_LOGI(
            WIFI_TAG,
            "Connecting to Wi-Fi..."
        );

        esp_err_t err = esp_wifi_connect();

        if (err != ESP_OK) {
            ESP_LOGW(
                WIFI_TAG,
                "Connect request failed: %s",
                esp_err_to_name(err)
            );

            xTaskNotifyGive(wifi_task_handle);
        }
    }
}

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data
)
{
    (void)arg;

    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            ESP_LOGI(
                WIFI_TAG,
                "Wi-Fi started; connection in %d ms",
                WIFI_RETRY_DELAY_MS
            );

            xTaskNotifyGive(wifi_task_handle);
        } else if (
            event_id == WIFI_EVENT_STA_DISCONNECTED
        ) {
            const wifi_event_sta_disconnected_t *event =
                event_data;

            xEventGroupClearBits(
                station_events,
                WIFI_READY_BIT | MQTT_READY_BIT
            );

            /* 保留已对时状态，断网继续走时 */
            ESP_LOGW(
                WIFI_TAG,
                "Disconnected, reason=%u; retry in %d ms",
                (unsigned int)event->reason,
                WIFI_RETRY_DELAY_MS
            );

            xTaskNotifyGive(wifi_task_handle);
        } else if (
            event_id == WIFI_EVENT_STA_CONNECTED
        ) {
            ESP_LOGI(
                WIFI_TAG,
                "Connected to access point; "
                "waiting for IP..."
            );
        }
    } else if (
        event_base == IP_EVENT &&
        event_id == IP_EVENT_STA_GOT_IP
    ) {
        const ip_event_got_ip_t *event = event_data;

        xEventGroupSetBits(
            station_events,
            WIFI_READY_BIT
        );

        ESP_LOGI(
            WIFI_TAG,
            "Got IP: " IPSTR,
            IP2STR(&event->ip_info.ip)
        );

        esp_err_t err = esp_netif_sntp_start();

        if (err == ESP_OK) {
            ESP_LOGI(
                TIME_TAG,
                "SNTP started; requesting network time"
            );
        } else {
            ESP_LOGW(
                TIME_TAG,
                "SNTP start failed: %s",
                esp_err_to_name(err)
            );
        }

        /*
         * 第一次获取 IP 时启动 MQTT。
         * 此后的断线由 MQTT 自身自动重连。
         */
        if (!mqtt_started) {
            err = esp_mqtt_client_start(mqtt_client);

            if (err == ESP_OK) {
                mqtt_started = true;
                ESP_LOGI(MQTT_TAG, "Client started");
            } else {
                ESP_LOGW(
                    MQTT_TAG,
                    "Client start failed: %s",
                    esp_err_to_name(err)
                );
            }
        }
    } else if (
        event_base == IP_EVENT &&
        event_id == IP_EVENT_STA_LOST_IP
    ) {
        xEventGroupClearBits(
            station_events,
            WIFI_READY_BIT
        );

        ESP_LOGW(WIFI_TAG, "IP address lost");
    }
}

static void wifi_init_station(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(
        esp_event_loop_create_default()
    );

    esp_netif_t *netif =
        esp_netif_create_default_wifi_sta();

    ESP_ERROR_CHECK(
        netif != NULL ? ESP_OK : ESP_ERR_NO_MEM
    );

    network_time_init();
    mqtt_init();

    wifi_init_config_t init_config =
        WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&init_config));

    ESP_ERROR_CHECK(
        esp_wifi_set_storage(WIFI_STORAGE_RAM)
    );

    BaseType_t result = xTaskCreate(
        wifi_connect_task,
        "wifi_connect",
        4096,
        NULL,
        3,
        &wifi_task_handle
    );

    ESP_ERROR_CHECK(
        result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM
    );

    ESP_ERROR_CHECK(
        esp_event_handler_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            wifi_event_handler,
            NULL
        )
    );

    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_GOT_IP,
            wifi_event_handler,
            NULL
        )
    );

    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_LOST_IP,
            wifi_event_handler,
            NULL
        )
    );

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .capable = true,
                .required = false
            }
        }
    };

    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA)
    );

    ESP_ERROR_CHECK(
        esp_wifi_set_config(
            WIFI_IF_STA,
            &wifi_config
        )
    );

    ESP_ERROR_CHECK(esp_wifi_start());
}

/* ================= OLED 字体 ================= */

static const uint8_t digit_font[10][5] = {
    {0x3E, 0x51, 0x49, 0x45, 0x3E},
    {0x00, 0x42, 0x7F, 0x40, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4B, 0x31},
    {0x18, 0x14, 0x12, 0x7F, 0x10},
    {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3C, 0x4A, 0x49, 0x49, 0x30},
    {0x01, 0x71, 0x09, 0x05, 0x03},
    {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1E}
};

static void get_glyph(char ch, uint8_t glyph[5])
{
    memset(glyph, 0, 5);

    if (ch >= '0' && ch <= '9') {
        memcpy(glyph, digit_font[ch - '0'], 5);
        return;
    }

    switch (ch) {
    case 'T': {
        const uint8_t data[5] =
            {0x01, 0x01, 0x7F, 0x01, 0x01};
        memcpy(glyph, data, 5);
        break;
    }
    case 'H': {
        const uint8_t data[5] =
            {0x7F, 0x08, 0x08, 0x08, 0x7F};
        memcpy(glyph, data, 5);
        break;
    }
    case 'L': {
        const uint8_t data[5] =
            {0x7F, 0x40, 0x40, 0x40, 0x40};
        memcpy(glyph, data, 5);
        break;
    }
    case 'C': {
        const uint8_t data[5] =
            {0x3E, 0x41, 0x41, 0x41, 0x22};
        memcpy(glyph, data, 5);
        break;
    }
    case 'W': {
        const uint8_t data[5] =
            {0x3F, 0x40, 0x38, 0x40, 0x3F};
        memcpy(glyph, data, 5);
        break;
    }
    case 'S': {
        const uint8_t data[5] =
            {0x46, 0x49, 0x49, 0x49, 0x31};
        memcpy(glyph, data, 5);
        break;
    }
    case '%': {
        const uint8_t data[5] =
            {0x23, 0x13, 0x08, 0x64, 0x62};
        memcpy(glyph, data, 5);
        break;
    }
    case ':':
        glyph[2] = 0x36;
        break;
    case '.':
        glyph[2] = 0x60;
        break;
    case '-':
        memset(glyph, 0x08, 5);
        break;
    default:
        break;
    }
}

static void draw_pixel(int x, int y)
{
    if (x < 0 || x >= 128 || y < 0 || y >= 64) {
        return;
    }

    screen[(y / 8) * 128 + x] |=
        (uint8_t)(1U << (y % 8));
}

static void draw_text(
    int x,
    int y,
    const char *text,
    int scale
)
{
    while (*text != '\0') {
        uint8_t glyph[5];
        get_glyph(*text, glyph);

        for (int col = 0; col < 5; col++) {
            for (int row = 0; row < 7; row++) {
                if (!(glyph[col] & (1U << row))) {
                    continue;
                }

                for (int dx = 0; dx < scale; dx++) {
                    for (int dy = 0; dy < scale; dy++) {
                        draw_pixel(
                            x + col * scale + dx,
                            y + row * scale + dy
                        );
                    }
                }
            }
        }

        x += 6 * scale;
        text++;
    }
}

/* ================= OLED 驱动 ================= */

static esp_err_t oled_command(
    i2c_master_dev_handle_t oled,
    const uint8_t *commands,
    size_t count
)
{
    uint8_t packet[32];

    if (count > sizeof(packet) - 1) {
        return ESP_ERR_INVALID_SIZE;
    }

    packet[0] = 0x00;
    memcpy(&packet[1], commands, count);

    return i2c_master_transmit(
        oled, packet, count + 1, 1000
    );
}

static esp_err_t oled_refresh(
    i2c_master_dev_handle_t oled
)
{
    const uint8_t commands[] = {
        0x21, 0x00, 0x7F,
        0x22, 0x00, 0x07
    };

    esp_err_t err = oled_command(
        oled, commands, sizeof(commands)
    );

    if (err != ESP_OK) {
        return err;
    }

    uint8_t packet[129];
    packet[0] = 0x40;

    for (int page = 0; page < 8; page++) {
        memcpy(
            &packet[1],
            &screen[page * 128],
            128
        );

        err = i2c_master_transmit(
            oled, packet, sizeof(packet), 1000
        );

        if (err != ESP_OK) {
            return err;
        }
    }

    return ESP_OK;
}

static void oled_init(i2c_master_dev_handle_t oled)
{
    vTaskDelay(pdMS_TO_TICKS(100));

    const uint8_t commands[] = {
        0xAE,
        0xD5, 0x80,
        0xA8, 0x3F,
        0xD3, 0x00,
        0x40,
        0x8D, 0x14,
        0x20, 0x00,
        0xA1,
        0xC8,
        0xDA, 0x12,
        0x81, 0x7F,
        0xD9, 0xF1,
        0xDB, 0x40,
        0xA4,
        0xA6
    };

    ESP_ERROR_CHECK(
        oled_command(
            oled, commands, sizeof(commands)
        )
    );

    memset(screen, 0, sizeof(screen));
    ESP_ERROR_CHECK(oled_refresh(oled));

    const uint8_t display_on = 0xAF;

    ESP_ERROR_CHECK(
        oled_command(oled, &display_on, 1)
    );
}

/* ================= SHT30 ================= */

static uint8_t sht30_crc(const uint8_t *data)
{
    uint8_t crc = 0xFF;

    for (int i = 0; i < 2; i++) {
        crc ^= data[i];

        for (int bit = 0; bit < 8; bit++) {
            if (crc & 0x80) {
                crc = (uint8_t)((crc << 1) ^ 0x31);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }

    return crc;
}

static esp_err_t sht30_read(
    i2c_master_dev_handle_t sensor,
    float *temperature,
    float *humidity
)
{
    const uint8_t command[] = {0x24, 0x00};

    esp_err_t err = i2c_master_transmit(
        sensor, command, sizeof(command), 100
    );

    if (err != ESP_OK) {
        return err;
    }

    vTaskDelay(pdMS_TO_TICKS(30));

    uint8_t data[6];

    err = i2c_master_receive(
        sensor, data, sizeof(data), 100
    );

    if (err != ESP_OK) {
        return err;
    }

    if (
        sht30_crc(&data[0]) != data[2] ||
        sht30_crc(&data[3]) != data[5]
    ) {
        return ESP_ERR_INVALID_CRC;
    }

    uint16_t raw_t =
        ((uint16_t)data[0] << 8) | data[1];

    uint16_t raw_h =
        ((uint16_t)data[3] << 8) | data[4];

    *temperature =
        -45.0f + 175.0f * raw_t / 65535.0f;

    *humidity = 100.0f * raw_h / 65535.0f;

    return ESP_OK;
}

/* ================= NVS 阈值保存 ================= */

static esp_err_t load_threshold(int *threshold)
{
    *threshold = DEFAULT_THRESHOLD;

    nvs_handle_t handle;

    esp_err_t err = nvs_open(
        "station", NVS_READONLY, &handle
    );

    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }

    if (err != ESP_OK) {
        return err;
    }

    int32_t value = DEFAULT_THRESHOLD;

    err = nvs_get_i32(
        handle, "threshold", &value
    );

    nvs_close(handle);

    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }

    if (err != ESP_OK) {
        return err;
    }

    if (
        value >= MIN_THRESHOLD &&
        value <= MAX_THRESHOLD
    ) {
        *threshold = (int)value;
    } else {
        ESP_LOGW(
            TAG,
            "Invalid saved threshold; using default"
        );
    }

    return ESP_OK;
}

static esp_err_t save_threshold(int threshold)
{
    nvs_handle_t handle;

    esp_err_t err = nvs_open(
        "station", NVS_READWRITE, &handle
    );

    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_i32(
        handle, "threshold", threshold
    );

    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }

    nvs_close(handle);
    return err;
}

/* ================= 主程序 ================= */

void app_main(void)
{
    /* 不自动擦除 NVS，保留已保存的阈值 */
    ESP_ERROR_CHECK(nvs_flash_init());

    station_events = xEventGroupCreate();

    ESP_ERROR_CHECK(
        station_events != NULL
            ? ESP_OK
            : ESP_ERR_NO_MEM
    );

    int threshold = DEFAULT_THRESHOLD;
    ESP_ERROR_CHECK(load_threshold(&threshold));

    ESP_LOGI(
        TAG, "Loaded threshold: %d C", threshold
    );

    ESP_ERROR_CHECK(gpio_reset_pin(LED_GPIO));

    ESP_ERROR_CHECK(
        gpio_set_direction(
            LED_GPIO, GPIO_MODE_OUTPUT
        )
    );

    ESP_ERROR_CHECK(gpio_set_level(LED_GPIO, 0));

    gpio_config_t button_config = {
        .pin_bit_mask = 1ULL << BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    ESP_ERROR_CHECK(gpio_config(&button_config));

    i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = I2C_SDA_GPIO,
        .scl_io_num = I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true
    };

    i2c_master_bus_handle_t bus = NULL;

    ESP_ERROR_CHECK(
        i2c_new_master_bus(&bus_config, &bus)
    );

    i2c_device_config_t sensor_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = SHT30_ADDRESS,
        .scl_speed_hz = 100000
    };

    i2c_master_dev_handle_t sensor = NULL;

    ESP_ERROR_CHECK(
        i2c_master_bus_add_device(
            bus, &sensor_config, &sensor
        )
    );

    i2c_device_config_t oled_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_ADDRESS,
        .scl_speed_hz = 100000
    };

    i2c_master_dev_handle_t oled = NULL;

    ESP_ERROR_CHECK(
        i2c_master_bus_add_device(
            bus, &oled_config, &oled
        )
    );

    oled_init(oled);
    wifi_init_station();

    /* 0 实时温湿度；1 最高最低；2 北京时间 */
    int page = 0;

    bool setting = false;
    int edited_threshold = threshold;

    bool have_sample = false;
    bool latest_ok = false;
    bool redraw = true;

    float temperature = 0.0f;
    float humidity = 0.0f;
    float max_temperature = 0.0f;
    float min_temperature = 0.0f;

    bool alarm_active = false;
    bool alarm_led_on = false;

    TickType_t last_blink = xTaskGetTickCount();

    int last_reading = gpio_get_level(BUTTON_GPIO);
    int stable_level = last_reading;

    bool press_active = false;
    bool long_handled = false;

    TickType_t press_started = 0;
    TickType_t last_change = xTaskGetTickCount();

    const TickType_t sample_interval =
        pdMS_TO_TICKS(SAMPLE_INTERVAL_MS);

    TickType_t last_sample =
        xTaskGetTickCount() - sample_interval;

    TickType_t last_report = xTaskGetTickCount();

    time_t last_clock_second = (time_t)-1;
    EventBits_t previous_status = 0;

    ESP_LOGI(
        TAG,
        "Short press: next page / increase threshold"
    );

    ESP_LOGI(
        TAG,
        "Hold K1 for 2 seconds: settings / save"
    );

    while (true) {
        TickType_t now = xTaskGetTickCount();

        /* ---------- 按键消抖 ---------- */

        int reading = gpio_get_level(BUTTON_GPIO);

        if (reading != last_reading) {
            last_reading = reading;
            last_change = now;
        }

        if (
            reading != stable_level &&
            (now - last_change) >=
                pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS)
        ) {
            stable_level = reading;

            if (stable_level == 0) {
                press_active = true;
                press_started = now;
                long_handled = false;
            } else {
                if (press_active && !long_handled) {
                    if (setting) {
                        edited_threshold++;

                        if (
                            edited_threshold >
                            MAX_THRESHOLD
                        ) {
                            edited_threshold =
                                MIN_THRESHOLD;
                        }

                        ESP_LOGI(
                            TAG,
                            "Editing threshold: %d C",
                            edited_threshold
                        );
                    } else {
                        page = (page + 1) % 3;

                        ESP_LOGI(
                            TAG, "Page %d", page + 1
                        );
                    }

                    redraw = true;
                }

                press_active = false;
            }
        }

        /* ---------- 长按进入／保存 ---------- */

        if (
            press_active &&
            stable_level == 0 &&
            reading == 0 &&
            !long_handled &&
            (now - press_started) >=
                pdMS_TO_TICKS(BUTTON_LONG_MS)
        ) {
            long_handled = true;

            if (!setting) {
                setting = true;
                edited_threshold = threshold;

                ESP_LOGI(
                    TAG,
                    "Enter settings: %d C",
                    edited_threshold
                );
            } else {
                esp_err_t err =
                    save_threshold(edited_threshold);

                if (err == ESP_OK) {
                    threshold = edited_threshold;
                    setting = false;

                    alarm_active = false;
                    alarm_led_on = false;
                    gpio_set_level(LED_GPIO, 0);

                    ESP_LOGI(
                        TAG,
                        "Saved threshold: %d C",
                        threshold
                    );
                } else {
                    ESP_LOGE(
                        TAG,
                        "Save failed: %s",
                        esp_err_to_name(err)
                    );
                }
            }

            redraw = true;
        }

        /* ---------- 两秒采样 ---------- */

        if ((now - last_sample) >= sample_interval) {
            last_sample = now;

            float new_temperature;
            float new_humidity;

            esp_err_t err = sht30_read(
                sensor,
                &new_temperature,
                &new_humidity
            );

            latest_ok = (err == ESP_OK);

            if (latest_ok) {
                temperature = new_temperature;
                humidity = new_humidity;

                if (!have_sample) {
                    max_temperature = temperature;
                    min_temperature = temperature;
                    have_sample = true;
                } else {
                    if (
                        temperature >
                        max_temperature
                    ) {
                        max_temperature = temperature;
                    }

                    if (
                        temperature <
                        min_temperature
                    ) {
                        min_temperature = temperature;
                    }
                }

                ESP_LOGI(
                    TAG,
                    "T: %.1f C | H: %.1f %%RH | "
                    "Max: %.1f C | Min: %.1f C | "
                    "Threshold: %d C",
                    temperature,
                    humidity,
                    max_temperature,
                    min_temperature,
                    threshold
                );
            } else {
                ESP_LOGW(
                    TAG,
                    "Sensor read failed: %s",
                    esp_err_to_name(err)
                );
            }

            redraw = true;
        }

        /* ---------- 告警：1°C 回差 ---------- */

        bool previous_alarm = alarm_active;

        if (!latest_ok) {
            alarm_active = false;
        } else if (
            !alarm_active &&
            temperature >= (float)threshold
        ) {
            alarm_active = true;
        } else if (
            alarm_active &&
            temperature <= (float)(threshold - 1)
        ) {
            alarm_active = false;
        }

        if (alarm_active != previous_alarm) {
            if (alarm_active) {
                alarm_led_on = true;
                last_blink = xTaskGetTickCount();
                gpio_set_level(LED_GPIO, 1);

                ESP_LOGW(
                    TAG,
                    "HIGH TEMPERATURE: %.1f C; "
                    "threshold: %d C",
                    temperature,
                    threshold
                );
            } else {
                alarm_led_on = false;
                gpio_set_level(LED_GPIO, 0);

                ESP_LOGI(
                    TAG,
                    "Alarm stopped: %s",
                    latest_ok
                        ? "temperature recovered"
                        : "sensor data invalid"
                );
            }
        }

        TickType_t blink_now = xTaskGetTickCount();

        if (
            alarm_active &&
            (blink_now - last_blink) >=
                pdMS_TO_TICKS(LED_BLINK_MS)
        ) {
            last_blink = blink_now;
            alarm_led_on = !alarm_led_on;

            gpio_set_level(
                LED_GPIO,
                alarm_led_on ? 1 : 0
            );
        }

        /* ---------- 每十秒 MQTT 上报 ---------- */

        TickType_t report_now = xTaskGetTickCount();

        if (
            (report_now - last_report) >=
                pdMS_TO_TICKS(MQTT_REPORT_MS)
        ) {
            last_report = report_now;

            mqtt_report(
                temperature,
                humidity,
                threshold,
                alarm_active,
                latest_ok
            );
        }

        /* ---------- 时间状态 ---------- */

        EventBits_t status =
            xEventGroupGetBits(station_events);

        time_t clock_second;
        time(&clock_second);

        if (
            status != previous_status ||
            clock_second != last_clock_second
        ) {
            previous_status = status;
            last_clock_second = clock_second;

            if (!setting && page == 2) {
                redraw = true;
            }
        }

        /* ---------- OLED ---------- */

        if (redraw) {
            char line1[32];
            char line2[32];

            memset(screen, 0, sizeof(screen));

            if (!setting && page == 2) {
                bool time_valid =
                    (status & TIME_SYNCED_BIT) != 0;

                if (time_valid) {
                    struct tm local_time;

                    localtime_r(
                        &clock_second,
                        &local_time
                    );

                    strftime(
                        line1,
                        sizeof(line1),
                        "%Y-%m-%d",
                        &local_time
                    );

                    strftime(
                        line2,
                        sizeof(line2),
                        "%H:%M:%S",
                        &local_time
                    );
                } else {
                    snprintf(
                        line1, sizeof(line1),
                        "---- -- --"
                    );

                    snprintf(
                        line2, sizeof(line2),
                        "--:--:--"
                    );
                }

                draw_text(0, 0, line1, 1);
                draw_text(0, 20, line2, 2);

                char status_line[24];

                snprintf(
                    status_line,
                    sizeof(status_line),
                    "W:%d S:%d",
                    (status & WIFI_READY_BIT) ? 1 : 0,
                    time_valid ? 1 : 0
                );

                draw_text(0, 50, status_line, 1);
            } else {
                if (setting) {
                    snprintf(
                        line1, sizeof(line1),
                        "T:%d C",
                        edited_threshold
                    );

                    snprintf(
                        line2, sizeof(line2),
                        "----"
                    );
                } else if (page == 0) {
                    if (latest_ok) {
                        snprintf(
                            line1, sizeof(line1),
                            "T:%.1f C",
                            temperature
                        );

                        snprintf(
                            line2, sizeof(line2),
                            "H:%.1f%%",
                            humidity
                        );
                    } else {
                        snprintf(
                            line1, sizeof(line1),
                            "T:--.- C"
                        );

                        snprintf(
                            line2, sizeof(line2),
                            "H:--.-%%"
                        );
                    }
                } else {
                    if (have_sample) {
                        snprintf(
                            line1, sizeof(line1),
                            "H:%.1f C",
                            max_temperature
                        );

                        snprintf(
                            line2, sizeof(line2),
                            "L:%.1f C",
                            min_temperature
                        );
                    } else {
                        snprintf(
                            line1, sizeof(line1),
                            "H:--.- C"
                        );

                        snprintf(
                            line2, sizeof(line2),
                            "L:--.- C"
                        );
                    }
                }

                draw_text(0, 8, line1, 2);
                draw_text(0, 36, line2, 2);
            }

            esp_err_t err = oled_refresh(oled);

            if (err != ESP_OK) {
                ESP_LOGW(
                    TAG,
                    "OLED refresh failed: %s",
                    esp_err_to_name(err)
                );
            }

            redraw = false;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
