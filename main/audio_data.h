/**
 * @file audio_data.h
 * @brief 嵌入式音频数据（由 raw2c.py 自动生成）
 *
 * PCM 16-bit 单声道 16000Hz 音频数据。
 * 共 1369728 采样（2739456 字节）
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

/** 指向嵌入音频数据的指针 */
extern const uint8_t audio_data[];

/** 嵌入音频数据的字节数 */
extern const size_t audio_data_size;

/** 嵌入音频数据的采样数（int16_t 为单位） */
#define AUDIO_SAMPLE_COUNT 1369728

/** 音频数据的字节数常量 */
#define AUDIO_DATA_SIZE 2739456
