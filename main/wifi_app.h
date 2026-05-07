/**
 * @file wifi_app.h
 * @brief WiFi 连接管理模块
 *
 * 提供 WiFi STA 模式连接管理，支持自动重连、IP 获取、信号强度查询。
 */
#pragma once
#include "esp_err.h"
#include <stdbool.h>

/* ============================
 * 配置项（请根据实际环境修改）
 * ============================ */
#define WIFI_SSID           "YOUR_WIFI_SSID"       // 修改为你的WiFi名称
#define WIFI_PASSWORD       "YOUR_WIFI_PASSWORD"   // 修改为你的WiFi密码
#define WIFI_MAX_RETRY      5                      // 最大重连次数

/**
 * @brief 初始化 WiFi STA 并连接
 * @return ESP_OK 成功，否则失败
 */
esp_err_t wifi_init_sta(void);

/**
 * @brief 查询 WiFi 是否已连接
 */
bool wifi_is_connected(void);

/**
 * @brief 获取本机 IP 地址字符串
 * @return IP 字符串，未连接时返回 "0.0.0.0"
 */
const char *wifi_get_ip_str(void);

/**
 * @brief 获取当前 WiFi 信号强度
 * @return RSSI (dBm)，未连接时返回 0
 */
int wifi_get_rssi(void);
