/**
 * @file memory_utils.c
 * @brief PSRAM/内存管理工具模块实现
 *
 * 实现了PSRAM检测、智能内存分配和内存状态诊断功能。
 * 使用 heap_caps 系列 API 来管理不同属性的内存区域。
 */
#include "memory_utils.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"

/* 日志标签 */
static const char *TAG = "MEMORY";

/* PSRAM可用性标志，通过psram_init()设置 */
static bool s_psram_available = false;

void psram_init(void) {
    /* 查询PSRAM的空闲空间和最大连续块 */
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t largest_psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);

    /* 只要存在空闲空间或连续块，就认为PSRAM可用 */
    if (free_psram > 0 || largest_psram > 0) {
        s_psram_available = true;
        ESP_LOGI(TAG, "✅ PSRAM检测成功，空闲: %zu KB", free_psram / 1024);
    } else {
        s_psram_available = false;
        ESP_LOGW(TAG, "⚠️  PSRAM未检测到，将使用内部SRAM");
    }

    /* 一并打印堆内存概要信息 */
    size_t free_heap = esp_get_free_heap_size();
    ESP_LOGI(TAG, "空闲堆内存: %zu KB, 空闲PSRAM: %zu KB", free_heap / 1024, free_psram / 1024);
}

bool is_psram_available(void) {
    return s_psram_available;
}

void *psram_malloc(size_t size) {
    void *ptr = NULL;
    /* PSRAM可用时优先从PSRAM分配 */
    if (s_psram_available) {
        ptr = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
        if (ptr != NULL) {
            ESP_LOGI(TAG, "从PSRAM分配 %zu 字节成功", size);
            return ptr;
        }
        ESP_LOGW(TAG, "PSRAM分配失败，回退到内部SRAM");
    }
    /* PSRAM不可用或分配失败时，使用标准malloc（内部SRAM） */
    ptr = malloc(size);
    if (ptr != NULL) {
        ESP_LOGI(TAG, "从内部SRAM分配 %zu 字节成功", size);
    }
    return ptr;
}

void psram_free(void *ptr) {
    /* 统一使用free释放（heap_caps分配的也可用free释放） */
    free(ptr);
}

void print_memory_info(const char *label) {
    /* 打印标签行，便于在日志中定位 */
    if (label != NULL) {
        ESP_LOGI(TAG, "===== %s =====", label);
    }

    /* 收集各类内存统计数据 */
    size_t free_heap = esp_get_free_heap_size();
    size_t min_free_heap = esp_get_minimum_free_heap_size();
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t min_free_psram = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
    size_t largest_psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    size_t free_sram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t largest_sram = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

    /* 输出格式化的内存状态报告 */
    ESP_LOGI(TAG, "总空闲内存: %zu KB（历史最低: %zu KB）", free_heap / 1024, min_free_heap / 1024);
    ESP_LOGI(TAG, "PSRAM  - 空闲: %zu KB, 最大连续: %zu KB（历史最低: %zu KB）",
             free_psram / 1024, largest_psram / 1024, min_free_psram / 1024);
    ESP_LOGI(TAG, "SRAM   - 空闲: %zu KB, 最大连续: %zu KB", free_sram / 1024, largest_sram / 1024);
}

bool check_memory_available(size_t needed_size) {
    size_t largest_block;

    /* 优先检查PSRAM是否有足够的连续空间 */
    if (s_psram_available) {
        largest_block = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
        if (largest_block >= needed_size) {
            ESP_LOGI(TAG, "PSRAM有足够连续内存: %zu KB（需要: %zu KB）",
                     largest_block / 1024, needed_size / 1024);
            return true;
        }
    }

    /* 回退检查内部SRAM */
    largest_block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    if (largest_block >= needed_size) {
        ESP_LOGI(TAG, "SRAM有足够连续内存: %zu KB（需要: %zu KB）",
                 largest_block / 1024, needed_size / 1024);
        return true;
    }

    /* 两种内存都不足 */
    ESP_LOGE(TAG, "没有足够连续内存！最大: %zu KB, 需要: %zu KB",
             largest_block / 1024, needed_size / 1024);
    return false;
}
