/**
 * @file i2s_spk.c
 * @brief I2S扬声器驱动模块实现（MAX98357A）
 *
 * 使用 ESP32-S3 的 I2S_NUM_1 发送音频数据到 MAX98357A。
 * 音频数据通过 C 数组嵌入固件，直接从 flash 读取播放。
 */
#include "i2s_spk.h"
/* #include "audio_data.h" */
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdlib.h>

/* 日志标签 */
static const char *TAG = "I2S_SPK";

/* I2S发送通道句柄 */
i2s_chan_handle_t tx_chan = NULL;

/* ========================
 * 音量控制
 * ======================== */
/** 当前音量 0~100，默认 80 */
static int s_volume = 80;

void i2s_spk_set_volume(int volume) {
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    s_volume = volume;
    ESP_LOGI(TAG, "音量设为 %d%%", s_volume);
}

int i2s_spk_get_volume(void) {
    return s_volume;
}

/* ========================
 * 播放任务控制
 * ======================== */
/*
static TaskHandle_t s_play_task = NULL;
static volatile bool s_stop_play = false;
*/

/*
 * 播放任务函数（暂注释，不使用离线音乐）
 *
static void play_task_func(void *arg) {
    size_t audio_bytes = audio_data_size;
    int total_samples = audio_bytes / sizeof(int16_t);
    const int16_t *pcm = (const int16_t *)audio_data;

    int chunk_size = 512;
    int played = 0;
    while (played < total_samples && !s_stop_play) {
        int remaining = total_samples - played;
        int to_send = (remaining < chunk_size) ? remaining : chunk_size;
        if (i2s_spk_write(pcm + played, to_send) != ESP_OK) {
            ESP_LOGE(TAG, "I2S 写入失败，已播放 %d/%d", played, total_samples);
            break;
        }
        played += to_send;
    }

    ESP_LOGI(TAG, "♪ 播放%s (%d/%d 采样)",
             s_stop_play ? "已停止" : "完成", played, total_samples);
    s_play_task = NULL;
    vTaskDelete(NULL);
}
*/

void i2s_spk_init(void) {
    i2s_chan_config_t chan_cfg = {
        .id = I2S_NUM_1,
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = 6,
        .dma_frame_num = 240,
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
        .intr_priority = 0,
    };
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_chan, NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE_SPK),
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_16BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_MONO,
            .slot_mask = I2S_STD_SLOT_LEFT,
            .ws_width = I2S_DATA_BIT_WIDTH_16BIT,
            .ws_pol = false,
            .bit_shift = true,
            .left_align = true,
            .big_endian = false,
            .bit_order_lsb = false,
        },
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = I2S_SPK_SCK_PIN,       /* GPIO15 */
            .ws = I2S_SPK_WS_PIN,          /* GPIO16 */
            .dout = I2S_SPK_DOUT_PIN,      /* GPIO7 */
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {0},
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_chan, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_chan));

    /*
    // 计算嵌入音频信息（暂注释，不使用离线音乐）
    size_t audio_bytes = audio_data_size;
    int total_samples = audio_bytes / sizeof(int16_t);
    float duration = (float)total_samples / SAMPLE_RATE_SPK;
    */

    ESP_LOGI(TAG, "I2S喇叭初始化完成：%dHz 16bit 单声道", SAMPLE_RATE_SPK);
    // ESP_LOGI(TAG, "   嵌入音频: %d 采样 (%.1f 秒)", total_samples, duration);
    ESP_LOGI(TAG, "   BCLK=GPIO15  WS=GPIO16  DOUT=GPIO7");
}

esp_err_t i2s_spk_write(const int16_t *buffer, size_t samples) {
    if (tx_chan == NULL || buffer == NULL || samples == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 应用软件音量缩放 */
    if (s_volume < 100) {
        if (s_volume == 0) {
            /* 静音：直接返回成功，不写入 I2S */
            return ESP_OK;
        }
        /* 分配栈上临时缓冲区（最大 512 采样 = 1024 字节） */
        int16_t scaled[512];
        if (samples > 512) samples = 512;

        for (size_t i = 0; i < samples; i++) {
            int32_t v = (int32_t)buffer[i] * s_volume / 100;
            scaled[i] = (v > 32767) ? 32767 : (v < -32767) ? -32767 : (int16_t)v;
        }
        buffer = scaled;
    }

    size_t bytes_written = 0;
    esp_err_t ret = i2s_channel_write(tx_chan, buffer,
                                       samples * sizeof(int16_t),
                                       &bytes_written, portMAX_DELAY);
    if (ret != ESP_OK || bytes_written != samples * sizeof(int16_t)) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

/*
void i2s_spk_play_embedded(void) {
    if (tx_chan == NULL) {
        ESP_LOGE(TAG, "喇叭未初始化");
        return;
    }
    if (s_play_task != NULL) {
        ESP_LOGW(TAG, "正在播放中，忽略重复请求");
        return;
    }

    size_t audio_bytes = audio_data_size;
    int total_samples = audio_bytes / sizeof(int16_t);
    ESP_LOGI(TAG, "♪ 启动播放任务 (%d 采样 / %.1f 秒)",
             total_samples, (float)total_samples / SAMPLE_RATE_SPK);

    s_stop_play = false;
    xTaskCreatePinnedToCore(play_task_func, "music_play", 4096,
                            NULL, 5, &s_play_task, 1);
}
*/

/*
void i2s_spk_stop(void) {
    if (s_play_task == NULL) {
        ESP_LOGW(TAG, "当前没有播放");
        return;
    }
    s_stop_play = true;
    ESP_LOGI(TAG, "♪ 已请求停止播放");
}
*/
