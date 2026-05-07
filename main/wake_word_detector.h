/**
 * @file wake_word_detector.h
 * @brief 唤醒词检测模块头文件
 *
 * 提供语音控制任务的入口函数和唤醒词触发回调函数。
 * 本模块独立于AFE（音频前端），直接使用wakenet原始接口进行检测。
 *
 * 支持两种模式：
 * - 本地模式（默认）：唤醒后进入命令词识别
 * - 云端模式：注册 audio_upload_cb 后，唤醒后采集3秒PCM并上传
 */
#pragma once
#include <stdint.h>
#include <stddef.h>

/**
 * @brief 云端音频上传回调类型
 * @param pcm     PCM 数据缓冲区（16bit/16kHz/单声道）
 * @param samples 采样点数（3秒=48000）
 */
typedef void (*audio_upload_cb_t)(const int16_t *pcm, size_t samples);

/**
 * @brief 语音唤醒词检测任务
 *
 * 流程：加载模型 → 创建检测器 → I2S采集 → 32bit转16bitPCM → wakenet检测
 * 此任务应通过 xTaskCreatePinnedToCore 创建，建议绑定到核心1。
 *
 * @param pvParameters 任务参数（未使用，传NULL）
 */
void voice_control_task(void *pvParameters);

/**
 * @brief 唤醒词检测到后的回调函数
 *
 * 执行操作：
 * 1. 翻转LED状态
 * 2. 打印当前内存状态
 */
void wake_word_trigger_callback(void);

/**
 * @brief 设置云端音频上传回调
 *
 * 注册后，唤醒词检测到将进入云端录音模式：
 * 1. 在内部循环中采集3秒 PCM 数据（16kHz/16bit/单声道）
 * 2. 采集完成后调用此回调上传
 * 3. 恢复唤醒词检测
 *
 * @param cb 回调函数，传 NULL 恢复本地命令词模式
 */
void wake_word_set_audio_upload_callback(audio_upload_cb_t cb);
