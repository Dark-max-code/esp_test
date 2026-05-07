/**
 * @file led_control.h
 * @brief LED指示灯控制模块头文件
 *
 * 提供LED的初始化、设置状态和翻转功能。
 * LED引脚通过宏 LED_PIN 定义，当前使用 GPIO18。
 */
#pragma once
#include "driver/gpio.h"
#include <stdbool.h>

/** @brief LED所连接的GPIO引脚号 */
#define LED_PIN GPIO_NUM_18

/**
 * @brief 初始化LED引脚（设置为推挽输出，默认点亮）
 */
void led_init(void);

/**
 * @brief 设置LED开关状态
 * @param on true=亮, false=灭
 */
void led_set(bool on);

/**
 * @brief 翻转LED状态（亮→灭 或 灭→亮）
 */
void led_toggle(void);
