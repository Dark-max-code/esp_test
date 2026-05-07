/**
 * @file mqtt_app.c
 * @brief MQTT 云连接模块实现
 *
 * 实现 EMQX 连接、状态上报、音频上传/下载、云端指令处理等功能。
 * 完整遵循 ESP32-S3 软件实现指南的 Topic 定义和状态机设计。
 */
#include "mqtt_app.h"
#include "wifi_app.h"
#include "i2s_mic.h"
#include "i2s_spk.h"
#include "led_control.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "esp_system.h"

static const char *TAG = "MQTT";

/* ============================
 * Topic 宏（MQTT_DEVICE_ID 自动拼接）
 * ============================ */
#define T_STATUS       "esp/" MQTT_DEVICE_ID "/status"
#define T_AUDIO_UP     "esp/" MQTT_DEVICE_ID "/audio/up"
#define T_LOG          "esp/" MQTT_DEVICE_ID "/log"
#define T_COMMAND      "esp/" MQTT_DEVICE_ID "/command"
#define T_AUDIO_DOWN   "esp/" MQTT_DEVICE_ID "/audio/down"

/* ============================
 * 全局状态
 * ============================ */
static esp_mqtt_client_handle_t s_mqtt_client = NULL;
static device_state_t s_device_state = DEVICE_STATE_IDLE;
static bool s_mqtt_connected = false;
static TimerHandle_t s_status_timer = NULL;

/* 重连间隔 */
static int s_reconnect_interval = 3;

/* TTS 播放控制 */
static volatile bool s_playing_tts = false;

/* ============================
 * 静态函数声明
 * ============================ */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data);
static void status_timer_callback(TimerHandle_t xTimer);
static void handle_command(const char *data, int len);
static void handle_audio_down(const uint8_t *data, int len);
static void tts_play_task(void *pvParameters);

/* ============================
 * 公共 API 实现
 * ============================ */

esp_err_t mqtt_app_start(void) {
    /* 创建状态定时器（每 5 秒触发一次） */
    s_status_timer = xTimerCreate("mqtt_status", pdMS_TO_TICKS(5000),
                                   pdTRUE, NULL, status_timer_callback);
    if (s_status_timer == NULL) {
        ESP_LOGE(TAG, "状态定时器创建失败");
        return ESP_FAIL;
    }

    /* 配置 MQTT 客户端 */
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = MQTT_BROKER_URI,
        .credentials.client_id = MQTT_DEVICE_ID,
        .session.keepalive = 60,
        .network.reconnect_timeout_ms = 3000,
        .buffer.size = 102400,      /* 必须与 CONFIG_MQTT_BUFFER_SIZE 一致 */
    };

    s_mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    if (s_mqtt_client == NULL) {
        ESP_LOGE(TAG, "MQTT 客户端初始化失败");
        xTimerDelete(s_status_timer, 0);
        return ESP_FAIL;
    }

    esp_mqtt_client_register_event(s_mqtt_client, ESP_EVENT_ANY_ID,
                                    mqtt_event_handler, NULL);
    esp_mqtt_client_start(s_mqtt_client);

    ESP_LOGI(TAG, "MQTT 客户端已启动，连接 %s", MQTT_BROKER_URI);
    return ESP_OK;
}

bool mqtt_app_is_connected(void) {
    return s_mqtt_connected;
}

void mqtt_app_set_state(device_state_t state) {
    s_device_state = state;
    mqtt_app_publish_status();  /* 状态变化立即上报 */
}

device_state_t mqtt_app_get_state(void) {
    return s_device_state;
}

void mqtt_app_publish_status(void) {
    if (!s_mqtt_connected || s_mqtt_client == NULL) return;

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) return;

    cJSON_AddNumberToObject(root, "rssi",   wifi_get_rssi());
    cJSON_AddNumberToObject(root, "volume", i2s_spk_get_volume());
    cJSON_AddStringToObject(root, "ip",     wifi_get_ip_str());

    const char *state_str = "idle";
    switch (s_device_state) {
        case DEVICE_STATE_LISTENING: state_str = "listening"; break;
        case DEVICE_STATE_PLAYING:   state_str = "playing";   break;
        case DEVICE_STATE_SPEAKING:  state_str = "speaking";  break;
        default:                     state_str = "idle";      break;
    }
    cJSON_AddStringToObject(root, "state",  state_str);
    cJSON_AddBoolToObject(root,   "online", true);

    char *json_str = cJSON_PrintUnformatted(root);
    if (json_str) {
        esp_mqtt_client_publish(s_mqtt_client, T_STATUS,
                                json_str, 0, 1, 0);
        free(json_str);
    }
    cJSON_Delete(root);
}

void mqtt_app_publish_audio(const int16_t *data, size_t samples) {
    if (!s_mqtt_connected || s_mqtt_client == NULL || data == NULL || samples == 0) {
        return;
    }
    int msg_id = esp_mqtt_client_publish(s_mqtt_client, T_AUDIO_UP,
                                          (const char *)data,
                                          samples * sizeof(int16_t), 1, 0);
    ESP_LOGI(TAG, "音频已上传: %zu 采样点 (%zu 字节), msg_id=%d",
             samples, samples * sizeof(int16_t), msg_id);
}

void mqtt_app_publish_log(const char *msg) {
    if (!s_mqtt_connected || s_mqtt_client == NULL || msg == NULL) return;
    esp_mqtt_client_publish(s_mqtt_client, T_LOG, msg, 0, 0, 0);
}

/* ============================
 * 状态定时器（每 5 秒）
 * ============================ */
static void status_timer_callback(TimerHandle_t xTimer) {
    mqtt_app_publish_status();
}

/* ============================
 * MQTT 事件处理器
 * ============================ */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data) {
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch (event_id) {

    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED — 已连接到 Broker");
        s_mqtt_connected = true;
        s_reconnect_interval = 3;   /* 重置重连间隔 */

        /* 订阅 Topic */
        esp_mqtt_client_subscribe(s_mqtt_client, T_COMMAND, 2);    /* QoS 2 */
        esp_mqtt_client_subscribe(s_mqtt_client, T_AUDIO_DOWN, 1); /* QoS 1 */
        ESP_LOGI(TAG, "已订阅: %s (QoS 2)", T_COMMAND);
        ESP_LOGI(TAG, "已订阅: %s (QoS 1)", T_AUDIO_DOWN);

        /* 启动状态定时器 */
        if (s_status_timer) xTimerStart(s_status_timer, 0);

        /* 连接成功后立即上报一次状态 */
        mqtt_app_set_state(DEVICE_STATE_IDLE);
        ESP_LOGI(TAG, "WiFi reconnected, IP: %s", wifi_get_ip_str());
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_DISCONNECTED");
        s_mqtt_connected = false;

        /* 停止状态定时器 */
        if (s_status_timer) xTimerStop(s_status_timer, 0);
        break;

    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d", event->msg_id);
        break;

    case MQTT_EVENT_DATA:
        /* 判断 Topic 分发处理 */
        if (event->topic_len == strlen(T_COMMAND) &&
            strncmp(event->topic, T_COMMAND, event->topic_len) == 0) {
            handle_command(event->data, event->data_len);
        } else if (event->topic_len == strlen(T_AUDIO_DOWN) &&
                   strncmp(event->topic, T_AUDIO_DOWN, event->topic_len) == 0) {
            handle_audio_down((const uint8_t *)event->data, event->data_len);
        }
        break;

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT_EVENT_ERROR");
        break;

    default:
        break;
    }
}

/* ============================
 * 命令处理（§2.4 下行控制指令）
 * ============================ */
static void handle_command(const char *data, int len) {
    cJSON *root = cJSON_ParseWithLength(data, len);
    if (root == NULL) {
        ESP_LOGE(TAG, "命令 JSON 解析失败: %.*s", len, data);
        return;
    }

    cJSON *cmd_item = cJSON_GetObjectItem(root, "cmd");
    cJSON *val_item = cJSON_GetObjectItem(root, "value");

    if (cmd_item == NULL || !cJSON_IsString(cmd_item)) {
        ESP_LOGW(TAG, "无效命令格式");
        cJSON_Delete(root);
        return;
    }

    const char *cmd   = cmd_item->valuestring;
    const char *value = (val_item && cJSON_IsString(val_item))
                        ? val_item->valuestring : "";

    if (strcmp(cmd, "play_music") == 0) {
        ESP_LOGI(TAG, "CMD: play_music - %s", value);
        mqtt_app_set_state(DEVICE_STATE_PLAYING);
        /* TODO: HTTP 音频流播放
         * http_stream_start(value, on_play_done_cb);
         */
        ESP_LOGW(TAG, "HTTP 流播放暂未实现，请实现 http_stream 模块");
        /* 暂时回到 idle，等实现 HTTP 流后移除 */
        mqtt_app_set_state(DEVICE_STATE_IDLE);

    } else if (strcmp(cmd, "tts_speak") == 0) {
        ESP_LOGI(TAG, "CMD: tts_speak - %s", value);
        mqtt_app_set_state(DEVICE_STATE_SPEAKING);
        s_playing_tts = true;

    } else if (strcmp(cmd, "stop") == 0) {
        ESP_LOGI(TAG, "CMD: stop");
        s_playing_tts = false;
        led_set(false);
        mqtt_app_set_state(DEVICE_STATE_IDLE);

    } else if (strcmp(cmd, "volume") == 0) {
        int vol = atoi(value);
        if (vol >= 0 && vol <= 100) {
            i2s_spk_set_volume(vol);
            ESP_LOGI(TAG, "CMD: volume -> %d", vol);
        } else {
            ESP_LOGW(TAG, "无效音量值: %s", value);
        }

    } else if (strcmp(cmd, "reboot") == 0) {
        ESP_LOGI(TAG, "CMD: reboot");
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();

    } else {
        ESP_LOGW(TAG, "未知命令: %s", cmd);
    }

    cJSON_Delete(root);
}

/* ============================
 * 音频下发处理（§2.5 TTS 播放）
 * ============================ */
/* 异步 TTS 播放消息结构 */
typedef struct {
    uint8_t *data;
    int len;
} audio_down_msg_t;

static void handle_audio_down(const uint8_t *data, int len) {
    if (len < 44) {
        ESP_LOGE(TAG, "音频数据过短: %d 字节（需 >= 44 含 WAV 头）", len);
        mqtt_app_set_state(DEVICE_STATE_IDLE);
        return;
    }

    /* MQTT 事件回调中 data 指针为临时内存，需要复制后异步处理 */
    audio_down_msg_t *msg = (audio_down_msg_t *)malloc(sizeof(audio_down_msg_t));
    if (msg == NULL) return;

    msg->data = (uint8_t *)malloc(len);
    if (msg->data == NULL) {
        free(msg);
        return;
    }
    memcpy(msg->data, data, len);
    msg->len = len;

    if (xTaskCreatePinnedToCore(tts_play_task, "tts_play",
                                 8192, msg, 10, NULL, 0) != pdPASS) {
        ESP_LOGE(TAG, "TTS 播放任务创建失败");
        free(msg->data);
        free(msg);
    }
}

static void tts_play_task(void *pvParameters) {
    audio_down_msg_t *msg = (audio_down_msg_t *)pvParameters;
    if (msg == NULL || msg->data == NULL) {
        if (msg) free(msg);
        vTaskDelete(NULL);
        return;
    }

    uint8_t *buf = msg->data;
    int len = msg->len;

    /* 跳过 WAV 头（44 字节），获取 PCM 数据 */
    int pcm_offset = 44;
    int pcm_bytes  = len - pcm_offset;
    int pcm_samples = pcm_bytes / (int)sizeof(int16_t);

    if (pcm_samples <= 0) {
        ESP_LOGE(TAG, "TTS: 无可播放 PCM 数据");
        goto tts_cleanup;
    }

    ESP_LOGI(TAG, "TTS 开始播放: %d 采样 (%.1f 秒 / %d 字节)",
             pcm_samples, (float)pcm_samples / RECORD_SAMPLE_RATE, pcm_bytes);

    mqtt_app_set_state(DEVICE_STATE_SPEAKING);

    const int16_t *pcm = (const int16_t *)(buf + pcm_offset);
    int chunk_size = 512;
    int played = 0;

    while (played < pcm_samples && s_playing_tts) {
        int remaining = pcm_samples - played;
        int to_play = (remaining < chunk_size) ? remaining : chunk_size;

        if (i2s_spk_write(pcm + played, to_play) != ESP_OK) {
            ESP_LOGE(TAG, "TTS: I2S 写入失败");
            break;
        }
        played += to_play;
    }

    ESP_LOGI(TAG, "TTS 播放完成: %d/%d 采样", played, pcm_samples);

    s_playing_tts = false;
    mqtt_app_set_state(DEVICE_STATE_IDLE);

tts_cleanup:
    free(buf);
    free(msg);
    vTaskDelete(NULL);
}
