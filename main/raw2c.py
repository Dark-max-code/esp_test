#!/usr/bin/env python3
"""将 music.raw 转换为 C 源文件和头文件"""

import os
import sys

RAW_PATH = "audio/music.raw"
C_PATH = "audio_data.c"
H_PATH = "audio_data.h"

# 读取二进制数据
with open(RAW_PATH, "rb") as f:
    data = f.read()

total_bytes = len(data)
total_samples = total_bytes // 2

# --- 生成 .h 文件 ---
with open(H_PATH, "w", encoding="utf-8") as f:
    f.write("""/**
 * @file audio_data.h
 * @brief 嵌入式音频数据（由 raw2c.py 自动生成）
 *
 * PCM 16-bit 单声道 16000Hz 音频数据。
 * 共 %(samples)d 采样（%(bytes)d 字节）
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

/** 指向嵌入音频数据的指针 */
extern const uint8_t audio_data[];

/** 嵌入音频数据的字节数 */
extern const size_t audio_data_size;

/** 嵌入音频数据的采样数（int16_t 为单位） */
#define AUDIO_SAMPLE_COUNT %(samples)d

/** 音频数据的字节数常量 */
#define AUDIO_DATA_SIZE %(bytes)d
""" % {"samples": total_samples, "bytes": total_bytes})

print("[OK] " + H_PATH)
print("  总字节: %d (%d KB)" % (total_bytes, total_bytes / 1024))
print("  总采样: %d" % total_samples)

# --- 生成 .c 文件 ---
# 每行输出 16 字节
bytes_per_row = 16

with open(C_PATH, "w", encoding="utf-8") as f:
    f.write("""/**
 * @file audio_data.c
 * @brief 嵌入式音频数据（由 raw2c.py 自动生成）
 */
#include "audio_data.h"

const uint8_t audio_data[] = {
""")
    for i in range(0, total_bytes, bytes_per_row):
        chunk = data[i:i + bytes_per_row]
        hex_str = ", ".join("0x%02x" % b for b in chunk)
        if i + bytes_per_row >= total_bytes:
            f.write("    " + hex_str + "\n")
        else:
            f.write("    " + hex_str + ",\n")
    f.write("""};

const size_t audio_data_size = sizeof(audio_data);
""")

print("[OK] " + C_PATH)


