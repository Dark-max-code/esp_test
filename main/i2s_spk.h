/**
 * @file i2s_spk.h
 * @brief I2S扬声器驱动模块（MAX98357A）
 *
 * MAX98357A 音频功放模块通过 I2S 接口接收音频数据，
 * 驱动 3W 喇叭播放声音。使用 I2S_NUM_1 独立控制器。
 *
 * 接线：
 *   MAX98357A LRC  -> GPIO16 (I2S1_WS)
 *   MAX98357A BCLK -> GPIO15 (I2S1_SCK)
 *   MAX98357A DIN  -> GPIO7  (I2S1_DOUT)
 */
#pragma once
#include "driver/i2s_std.h"
#include <stdint.h>
#include <stddef.h>

/** @brief I2S1 字选择（声道时钟）引脚 */
#define I2S_SPK_WS_PIN  GPIO_NUM_16
/** @brief I2S1 位时钟引脚 */
#define I2S_SPK_SCK_PIN GPIO_NUM_15
/** @brief I2S1 数据输出引脚，接 MAX98357A DIN */
#define I2S_SPK_DOUT_PIN GPIO_NUM_7
/** @brief 喇叭播放采样率（16000Hz，与嵌入式音频匹配） */
#define SAMPLE_RATE_SPK 16000

/**
 * @brief I2S发送通道句柄，供其他模块使用
 */
extern i2s_chan_handle_t tx_chan;

/**
 * @brief 初始化I2S扬声器（MAX98357A）
 *
 * 配置 I2S_NUM_1 为 TX 标准模式，16位/16000Hz/单声道。
 */
void i2s_spk_init(void);

/*
 * 离线音乐相关（暂注释）
 *
void i2s_spk_play_embedded(void);
void i2s_spk_stop(void);
*/

/**
 * @brief 向 I2S 写入 PCM 音频数据（阻塞，自动应用音量缩放）
 * @param buffer PCM数据缓冲区（int16_t 格式）
 * @param samples 采样数
 * @return ESP_OK 成功，否则失败
 */
esp_err_t i2s_spk_write(const int16_t *buffer, size_t samples);

/**
 * @brief 设置扬声器音量
 * @param volume 音量值 0（静音）~ 100（最大）
 */
void i2s_spk_set_volume(int volume);

/**
 * @brief 获取当前音量
 * @return 当前音量值 0~100
 */
int i2s_spk_get_volume(void);
