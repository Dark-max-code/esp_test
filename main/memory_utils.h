/**
 * @file memory_utils.h
 * @brief PSRAM/内存管理工具模块头文件
 *
 * 提供PSRAM检测、优先分配、内存状态打印等功能。
 * 用于在具有外部PSRAM的ESP32-S3开发板上优化内存使用。
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

/**
 * @brief 检测PSRAM（外部伪静态RAM）并初始化状态标志
 *
 * 通过查询heap_caps的空间信息判断PSRAM是否可用。
 * 应在系统启动时尽早调用。
 */
void psram_init(void);

/**
 * @brief 查询PSRAM是否可用
 * @return true  PSRAM可用
 * @return false PSRAM不可用
 */
bool is_psram_available(void);

/**
 * @brief 优先从PSRAM分配内存，失败则回退到内部SRAM
 * @param size 需要分配的字节数
 * @return 分配成功返回内存指针，失败返回NULL
 */
void *psram_malloc(size_t size);

/** @brief 释放psram_malloc分配的内存 */
void psram_free(void *ptr);

/**
 * @brief 打印详细的内存状态信息（用于调试）
 * @param label 状态标签，如"系统启动"、"初始化前"等
 */
void print_memory_info(const char *label);

/**
 * @brief 检查是否有足够的连续内存块
 * @param needed_size 需要的连续内存大小（字节）
 * @return true  有足够连续内存
 * @return false 没有足够连续内存
 */
bool check_memory_available(size_t needed_size);
