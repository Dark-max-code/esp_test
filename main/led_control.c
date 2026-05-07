/**
 * @file led_control.c
 * @brief LED指示灯控制模块实现
 *
 * 采用状态变量 s_led_state 记录当前LED状态，
 * 提供初始化、设置和翻转三个基本操作。
 */
#include "led_control.h"
#include "esp_log.h"

/* 日志标签 */
static const char *TAG = "LED";

/* LED当前状态（true=亮, false=灭） */
static bool s_led_state = false;

void led_init(void) {
    /* 复位GPIO到默认状态 */
    gpio_reset_pin(LED_PIN);
    /* 设置为推挽输出模式 */
    gpio_set_direction(LED_PIN, GPIO_MODE_OUTPUT);
    /* 默认点亮LED（低电平有效） */
    gpio_set_level(LED_PIN, 0);
    s_led_state = true;
    ESP_LOGI(TAG, "LED初始化完成（默认开启）");
}

void led_set(bool on) {
    s_led_state = on;
    gpio_set_level(LED_PIN, on ? 0 : 1);   /* 低电平有效：on→LOW, off→HIGH */
}

void led_toggle(void) {
    s_led_state = !s_led_state;
    gpio_set_level(LED_PIN, s_led_state ? 0 : 1);  /* 低电平有效 */
    ESP_LOGI(TAG, "LED %s", s_led_state ? "开启" : "关闭");
}
