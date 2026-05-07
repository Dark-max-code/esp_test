/**
 * @file mqtt_app.h
 * @brief MQTT 云连接模块
 *
 * 基于 ESP-MQTT 组件实现与 EMQX Broker 的通信。
 * 根据软件实现指南定义全部 Topic，管理设备状态机。
 */
#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ============================
 * 云端配置（请根据实际环境修改）
 * ============================ */
#define MQTT_BROKER_URI     "mqtt://192.168.1.100:1883"   // 运行云端服务的电脑IP
#define MQTT_DEVICE_ID      "esp32_s3_01"                 // 设备ID，需唯一

/* 录音参数（与指南一致） */
#define RECORD_SAMPLE_RATE  16000
#define RECORD_SECONDS      3
#define RECORD_SAMPLE_COUNT (RECORD_SECONDS * RECORD_SAMPLE_RATE)  /* 48000 采样 */
#define RECORD_BUFFER_SIZE  (RECORD_SAMPLE_COUNT * sizeof(int16_t)) /* 96000 字节 */

/* ============================
 * 设备状态（匹配软件指南 §3.1）
 * ============================ */
typedef enum {
    DEVICE_STATE_IDLE = 0,      /* 待命状态，等待唤醒 */
    DEVICE_STATE_LISTENING,     /* 正在录音中 */
    DEVICE_STATE_PLAYING,       /* 正在播放音乐（HTTP Stream） */
    DEVICE_STATE_SPEAKING,      /* 正在播报 TTS */
} device_state_t;

/* ============================
 * 公共 API
 * ============================ */

/**
 * @brief 启动 MQTT 客户端
 * @return ESP_OK 成功，否则失败
 * @note 需在 WiFi 连接后调用
 */
esp_err_t mqtt_app_start(void);

/**
 * @brief 查询 MQTT 是否已连接
 */
bool mqtt_app_is_connected(void);

/**
 * @brief 设置设备状态（会自动立即上报一次状态）
 */
void mqtt_app_set_state(device_state_t state);

/**
 * @brief 获取当前设备状态
 */
device_state_t mqtt_app_get_state(void);

/**
 * @brief 发布 PCM 音频数据到音频上传 Topic (esp/{id}/audio/up)
 *
 * 此函数由 wake_word_detector 的云端录音状态机在录音完成后调用。
 * 数据格式：16kHz / 16bit / 单声道 / 小端序，约 48000 采样 / 96000 字节。
 *
 * @param data    PCM 数据指针
 * @param samples 采样点数
 */
void mqtt_app_publish_audio(const int16_t *data, size_t samples);

/**
 * @brief 立即上报一次设备状态到云端
 */
void mqtt_app_publish_status(void);

/**
 * @brief 发布调试日志到云端 (esp/{id}/log)
 */
void mqtt_app_publish_log(const char *msg);
