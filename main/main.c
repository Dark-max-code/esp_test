/**
 * @file main.c
 * @brief 语音LED控制系统主入口
 *
 * 系统初始化流程：
 * 1. 检测PSRAM（外部RAM）状态
 * 2. 初始化LED指示灯
 * 3. 初始化I2S麦克风和喇叭
 * 4. 连接 WiFi
 * 5. 启动 MQTT 客户端（连接云端 EMQX Broker）
 * 6. 注册云端录音回调
 * 7. 创建语音唤醒词检测任务（绑定到核心1）
 *
 * 双模式说明：
 * - 云端模式：MQTT 连接成功后启用，唤醒→录音→上传→等待云端指令
 * - 本地模式：MQTT 未连接或回调未注册时，唤醒→本地命令词识别
 *
 * @note 如需使用本地命令词模式，将 main.c 中
 *       wake_word_set_audio_upload_callback(mqtt_app_start_recording);
 *       一行注释掉即可。
 */
#include <stdio.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "led_control.h"
#include "i2s_mic.h"
#include "i2s_spk.h"
#include "memory_utils.h"
#include "wake_word_detector.h"
#include "wifi_app.h"
#include "mqtt_app.h"

/* 日志标签 */
static const char *TAG = "MAIN";

/* WiFi 连接等待超时（毫秒） */
#define WIFI_WAIT_TIMEOUT_MS  30000

void app_main(void) {
    ESP_LOGI(TAG, "=== 语音LED控制系统（云端+本地双模式）===");

    // 1. 检测PSRAM
    psram_init();
    print_memory_info("系统启动");

    // 2. 初始化硬件
    led_init();
    i2s_mic_init();
    i2s_spk_init();

    // 3. 连接 WiFi
    ESP_LOGI(TAG, "正在连接 WiFi...");
    ESP_ERROR_CHECK(wifi_init_sta());

    // 4. 等待 WiFi 连接（最多等待 30 秒）
    int wait_ms = 0;
    while (!wifi_is_connected() && wait_ms < WIFI_WAIT_TIMEOUT_MS) {
        vTaskDelay(pdMS_TO_TICKS(100));
        wait_ms += 100;
    }

    if (wifi_is_connected()) {
        ESP_LOGI(TAG, "WiFi 已连接，IP: %s", wifi_get_ip_str());

        // 5. 启动 MQTT 客户端
        esp_err_t mqtt_ret = mqtt_app_start();
        if (mqtt_ret == ESP_OK) {
            ESP_LOGI(TAG, "MQTT 客户端已启动（等待连接事件）");

        // 6. 注册云端音频上传回调
        //    唤醒词触发 → voice_control_task 内部录音 3 秒 → 调此回调上传
        //    函数签名: void callback(const int16_t *pcm, size_t samples)
        wake_word_set_audio_upload_callback(mqtt_app_publish_audio);
        ESP_LOGI(TAG, "云端模式已启用：唤醒→录音→上传");
        } else {
            ESP_LOGE(TAG, "MQTT 启动失败，回退到本地命令词模式");
        }
    } else {
        ESP_LOGW(TAG, "WiFi 连接超时（%d 秒），回退到本地命令词模式",
                 WIFI_WAIT_TIMEOUT_MS / 1000);
    }

    // 7. 启动语音控制任务（绑定到核心1）
    //    本地模式：唤醒→命令词识别
    //    云端模式：唤醒→录音上传（通过回调）
    BaseType_t task_ret = xTaskCreatePinnedToCore(
        voice_control_task,   /* 任务函数 */
        "voice_ctrl",         /* 任务名称 */
        49152,                /* 任务栈大小（含模型加载 + 云端录音缓冲区） */
        NULL,                 /* 任务参数 */
        5,                    /* 任务优先级 */
        NULL,                 /* 任务句柄 */
        1                     /* 绑定到核心1 */
    );

    if (task_ret == pdPASS) {
        ESP_LOGI(TAG, "语音控制任务创建成功");
    } else {
        ESP_LOGE(TAG, "语音控制任务创建失败！");
    }

    ESP_LOGI(TAG, "系统就绪 - 说\"你好小智\"唤醒");
}
