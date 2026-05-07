/**
 * @file i2s_mic.h
 * @brief I2S麦克风驱动模块头文件
 *
 * 负责初始化I2S接口并从MEMS麦克风（如INMP441）采集音频数据。
 * 使用32位数据位宽读取，符合MEMS麦克风输出24位数据在32位帧中的格式。
 * 提供统一的 i2s_mic_read_i32() 接口读取原始32位音频采样。
 */
#pragma once
#include "driver/i2s_std.h"
#include <stdint.h>
#include <stddef.h>

/** @brief I2S 字选择（声道时钟）引脚，用于区分左右声道数据 */
#define I2S_WS_PIN  GPIO_NUM_4
/** @brief I2S 位时钟引脚，提供数据同步时钟 */
#define I2S_SCK_PIN GPIO_NUM_5
/** @brief I2S 数据输入引脚，连接麦克风的SD（串行数据）输出 */
#define I2S_SD_PIN  GPIO_NUM_6
/** @brief 音频采样率，标准语音识别使用16kHz */
#define SAMPLE_RATE 16000

/**
 * @brief I2S接收通道句柄
 *
 * 声明为外部变量，供其他模块（如wake_word_detector）直接使用。
 * 在 i2s_mic.c 中定义并初始化。
 */
extern i2s_chan_handle_t rx_chan;

/**
 * @brief 初始化I2S麦克风接口
 *
 * 配置参数：
 * - 使用 I2S_NUM_0 端口
 * - 主模式（Master），I2S提供时钟
 * - 32位数据位宽，单声道
 * - 6个DMA描述符，每帧240个采样
 * - bit_shift=true + left_align=true（标准I2S左对齐格式）
 *
 * @note 此配置与 xiaozhi-esp32 的 NoAudioCodecDuplex 方案完全一致
 */
void i2s_mic_init(void);

/**
 * @brief 读取32位原始音频采样数据
 * @param buffer  输出缓冲区，长度至少 samples 个 int32_t
 * @param samples 需要读取的采样数
 * @return ESP_OK 成功，ESP_FAIL 读取失败，ESP_ERR_INVALID_ARG 参数错误
 * @note 返回的数据需要右移12位得到16位PCM（硬件输出24位数据在32位帧中）
 */
esp_err_t i2s_mic_read_i32(int32_t *buffer, size_t samples);
