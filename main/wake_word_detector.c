/**
 * @file wake_word_detector.c
 * @brief 语音控制模块（基于 xiaozhi-esp32 架构移植）
 *
 * 设计架构（参考 xiaozhi-esp32）：
 * - 单一线程持续读取I2S音频
 * - STATE_WAKE: 每帧送入wakenet检测唤醒词
 * - STATE_COMMAND: 唤醒后每帧送入Multinet检测命令词
 * - 所有LED反馈通过计数器非阻塞完成，永不阻塞音频流
 * - 命令执行通过回调函数完成
 *
 * @note 核心原则：永不调用 vTaskDelay 阻塞音频读取，确保 I2S DMA 数据连续
 */
#include "wake_word_detector.h"
#include "i2s_mic.h"
#include "i2s_spk.h"
#include "led_control.h"
#include "memory_utils.h"

#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

/* Wakenet 唤醒词识别 */
#include "esp_wn_iface.h"
#include "esp_wn_models.h"

/* Multinet 命令词识别 */
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"

/* 模型分区加载 */
#include "model_path.h"

/* 日志标签 */
static const char *TAG = "VOICE_CTRL";

/* ========================
 * 命令ID定义
 * 参考 xiaozhi LocalCommandManager 模式
 * ======================== */
#define CMD_LIGHT_ON    0
#define CMD_LIGHT_OFF   1
#define CMD_PLAY_MUSIC  2
#define CMD_STOP        3
#define CMD_VOLUME_UP   4
#define CMD_VOLUME_DOWN 5
#define CMD_VOLUME_MAX  6
#define CMD_VOLUME_MUTE 7

/* ========================
 * 检测参数
 * ======================== */
#define MN_TIMEOUT_MS       600000
#define MN_THRESHOLD        0.1f    // 降低阈值提高灵敏度（原0.2检测到概率仅0.26）
#define CHUNK_SIZE          512
#define LED_FLASH_STEPS     6       // 3次闪烁 (开+关)×3

/* 云端录音参数 */
#define CLOUD_RECORD_SECONDS    3
#define CLOUD_SAMPLE_RATE       16000
#define CLOUD_RECORD_SAMPLES    (CLOUD_RECORD_SECONDS * CLOUD_SAMPLE_RATE)  // 48000
#define CLOUD_RECORD_BUFFER     (CLOUD_RECORD_SAMPLES * sizeof(int16_t))     // 96000 bytes

/* ========================
 * 检测状态机
 * ======================== */
typedef enum {
    STATE_WAKE,
    STATE_COMMAND,
    STATE_CLOUD_RECORD,     // 云端录音模式：唤醒后采集3秒PCM
} detector_state_t;

/* ========================
 * 全局状态变量
 * ======================== */
static int s_led_flash_count = 0;  // 非阻塞LED闪烁计数器

/* 云端录音回调（NULL = 本地命令词模式） */
static audio_upload_cb_t s_audio_upload_cb = NULL;
static int16_t *s_cloud_record_buf = NULL;  // 录音缓冲区
static int s_cloud_record_count = 0;         // 录音采样计数器

/* ========================
 * 静态函数声明
 * ======================== */
static void print_audio_stats(const int16_t *pcm, int samples);
static void execute_command(int command_id);

/* ========================
 * 唤醒词回调（非阻塞）
 * ======================== */
void wake_word_trigger_callback(void) {
    s_led_flash_count = LED_FLASH_STEPS;
    print_memory_info("唤醒");
}

void wake_word_set_audio_upload_callback(audio_upload_cb_t cb) {
    s_audio_upload_cb = cb;
    if (cb != NULL) {
        ESP_LOGI(TAG, "云端录音模式已启用");
    } else {
        ESP_LOGI(TAG, "云端录音模式已禁用，恢复本地命令词模式");
    }
}

/* ========================
 * 命令执行
 * ======================== */
static void execute_command(int command_id) {
    switch (command_id) {
        case CMD_LIGHT_ON:
            led_set(true);
            ESP_LOGI(TAG, "⚡ 开灯");
            break;
        case CMD_LIGHT_OFF:
            led_set(false);
            ESP_LOGI(TAG, "⚡ 关灯");
            break;
        /*
        case CMD_PLAY_MUSIC:
            ESP_LOGI(TAG, "♪ 播放音乐");
            i2s_spk_play_embedded();
            break;
        */
        /*
        case CMD_STOP:
            ESP_LOGI(TAG, "⏹ 停止播放");
            i2s_spk_stop();
            break;
        */
        case CMD_VOLUME_UP: {
            int vol = i2s_spk_get_volume() + 10;
            if (vol > 100) vol = 100;
            i2s_spk_set_volume(vol);
            ESP_LOGI(TAG, "🔊 音量 +10 → %d%%", vol);
            break;
        }
        case CMD_VOLUME_DOWN: {
            int vol = i2s_spk_get_volume() - 10;
            if (vol < 0) vol = 0;
            i2s_spk_set_volume(vol);
            ESP_LOGI(TAG, "🔉 音量 -10 → %d%%", vol);
            break;
        }
        case CMD_VOLUME_MAX:
            i2s_spk_set_volume(100);
            ESP_LOGI(TAG, "🔊 音量最大");
            break;
        case CMD_VOLUME_MUTE:
            i2s_spk_set_volume(0);
            ESP_LOGI(TAG, "🔇 静音");
            break;
        default:
            ESP_LOGW(TAG, "未知命令: %d", command_id);
            break;
    }
}

/* ========================
 * 音频调试统计
 * ======================== */
static void print_audio_stats(const int16_t *pcm, int samples) {
    int32_t sum = 0;
    int peak = 0, zeros = 0;
    for (int i = 0; i < samples; i++) {
        int s = pcm[i];
        if (s < 0) s = -s;
        sum += s;
        if (s > peak) peak = s;
        if (pcm[i] == 0) zeros++;
    }
    ESP_LOGI(TAG, "音频 - 峰值:%d 平均:%d 零值:%d/%d", peak, sum / samples, zeros, samples);
}

/* ========================
 * Multinet 初始化
 * ======================== */
static bool init_multinet(srmodel_list_t *models,
                           const esp_mn_iface_t **out_multinet,
                           model_iface_data_t **out_mn_data) {
    char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, "cn");
    if (mn_name == NULL) {
        ESP_LOGW(TAG, "未找到Multinet模型");
        return false;
    }
    ESP_LOGI(TAG, "Multinet: %s", mn_name);

    const esp_mn_iface_t *multinet = esp_mn_handle_from_name(mn_name);
    if (multinet == NULL) { ESP_LOGE(TAG, "Multinet句柄失败"); return false; }

    model_iface_data_t *mn_data = multinet->create(mn_name, MN_TIMEOUT_MS);
    if (mn_data == NULL) { ESP_LOGE(TAG, "Multinet创建失败"); return false; }

    multinet->set_det_threshold(mn_data, MN_THRESHOLD);

    if (esp_mn_commands_alloc(multinet, mn_data) != ESP_OK) {
        ESP_LOGE(TAG, "命令链表失败");
        multinet->destroy(mn_data);
        return false;
    }

    esp_mn_commands_add(CMD_LIGHT_ON, "kai deng");
    esp_mn_commands_add(CMD_LIGHT_OFF, "guan deng");
    // esp_mn_commands_add(CMD_PLAY_MUSIC, "bo fang yin yue");  // 离线音乐暂注释
    // esp_mn_commands_add(CMD_STOP, "ting zhi bo fang");  // 离线音乐暂注释
    // esp_mn_commands_add(CMD_STOP, "ting zhi");
    esp_mn_commands_add(CMD_VOLUME_UP, "yin liang jia");
    esp_mn_commands_add(CMD_VOLUME_UP, "da sheng dian");
    esp_mn_commands_add(CMD_VOLUME_DOWN, "yin liang jian");
    esp_mn_commands_add(CMD_VOLUME_DOWN, "xiao sheng dian");
    esp_mn_commands_add(CMD_VOLUME_MAX, "zui da yin liang");
    esp_mn_commands_add(CMD_VOLUME_MUTE, "jing yin");

    esp_mn_error_t *mn_err = esp_mn_commands_update();
    if (mn_err != NULL && mn_err->num > 0) {
        ESP_LOGW(TAG, "%d个命令无法解析", mn_err->num);
    }

    multinet->print_active_speech_commands(mn_data);
    ESP_LOGI(TAG, "Multinet就绪 - chunk:%d 阈值:%.1f",
             multinet->get_samp_chunksize(mn_data), MN_THRESHOLD);

    *out_multinet = multinet;
    *out_mn_data = mn_data;
    return true;
}

static void deinit_multinet(const esp_mn_iface_t *multinet,
                             model_iface_data_t *mn_data) {
    if (multinet && mn_data) multinet->destroy(mn_data);
    esp_mn_commands_free();
}

/*
 * ==================================================================
 * 主任务函数 - 单线程音频处理管道
 *
 * 每帧流程：
 *   I2S → raw_buffer(32bit) → pcm_buffer(16bit PCM)
 *                                   ↓
 *       STATE_WAKE:    wakenet->detect()  → 唤醒 → STATE_COMMAND
 *       STATE_COMMAND: multinet->detect() → 命令 → 执行回调
 *
 * 参考 xiaozhi-esp32 的 Feed() 设计模式：
 * - EspWakeWord::Feed()      — wakenet 纯唤醒
 * - CustomWakeWord::Feed()   — multinet 命令检测
 * - LocalCommandManager      — 命令注册执行
 * ==================================================================
 */
void voice_control_task(void *pvParameters) {
    ESP_LOGI(TAG, "=== 语音控制启动 ===");

    if (rx_chan == NULL) {
        ESP_LOGE(TAG, "I2S未初始化");
        vTaskDelete(NULL);
        return;
    }

    print_memory_info("初始化前");

    /* ----- 加载模型 ----- */
    srmodel_list_t *models = esp_srmodel_init("model");
    if (models == NULL) { ESP_LOGE(TAG, "模型加载失败"); vTaskDelete(NULL); return; }
    ESP_LOGI(TAG, "模型数: %d", models->num);
    for (int i = 0; i < models->num; i++)
        ESP_LOGI(TAG, "  [%d] %s", i, models->model_name[i]);

    /* ----- 初始化 Wakenet ----- */
    char *wn_model_name = esp_srmodel_filter(models, ESP_WN_PREFIX, NULL);
    if (wn_model_name == NULL) { ESP_LOGE(TAG, "无唤醒词模型"); vTaskDelete(NULL); return; }
    ESP_LOGI(TAG, "唤醒词: %s", wn_model_name);

    const esp_wn_iface_t *wakenet = esp_wn_handle_from_name(wn_model_name);
    model_iface_data_t *wakenet_data = wakenet->create(wn_model_name, DET_MODE_90);  // 90%检测率，更灵敏
    if (wakenet_data == NULL) { ESP_LOGE(TAG, "Wakenet创建失败"); vTaskDelete(NULL); return; }
    int wn_chunksize = wakenet->get_samp_chunksize(wakenet_data);
    ESP_LOGI(TAG, "Wakenet就绪 - chunk:%d", wn_chunksize);

    /* ----- 初始化 Multinet ----- */
    const esp_mn_iface_t *multinet = NULL;
    model_iface_data_t *mn_data = NULL;
    bool multinet_ok = init_multinet(models, &multinet, &mn_data);
    if (!multinet_ok) ESP_LOGW(TAG, "无Multinet，仅唤醒");

    /* ----- 分配缓冲区（先初始化为 NULL，避免 goto cleanup 未初始化问题） ----- */
    int32_t *raw_buffer = NULL;
    int16_t *pcm_buffer = NULL;

    raw_buffer = heap_caps_malloc(wn_chunksize * sizeof(int32_t),
        MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!raw_buffer) raw_buffer = heap_caps_malloc(wn_chunksize * sizeof(int32_t), MALLOC_CAP_INTERNAL);
    if (!raw_buffer) { ESP_LOGE(TAG, "raw分配失败"); goto cleanup_all; }

    pcm_buffer = heap_caps_malloc(wn_chunksize * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    if (!pcm_buffer) { ESP_LOGE(TAG, "pcm分配失败"); goto cleanup_all; }

    /* 提前分配云端录音缓冲区（96KB，仅在云端模式下使用） */
    s_cloud_record_buf = heap_caps_malloc(CLOUD_RECORD_BUFFER, MALLOC_CAP_INTERNAL);
    if (s_cloud_record_buf == NULL) {
        ESP_LOGW(TAG, "云端录音缓冲区分配失败（%d 字节，不影响本地模式）", CLOUD_RECORD_BUFFER);
    }

    print_memory_info("初始化后");
    ESP_LOGI(TAG, "就绪！说\"你好小智\"唤醒");

    /* ----- I2S 暖机 ----- */
    ESP_LOGI(TAG, "I2S暖机...");
    for (int i = 0; i < 10; i++) i2s_mic_read_i32(raw_buffer, wn_chunksize);

    /* ----- 主循环（永不阻塞音频流） ----- */
    detector_state_t state = STATE_WAKE;
    int debug_count = 0;

    while (1) {
        /* 读取I2S */
        if (i2s_mic_read_i32(raw_buffer, wn_chunksize) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        /* 32bit → 16bit PCM（右移16位）
         *
         * 麦克风输出24位数据，left_align放入32位容器 = 24位值 << 8。
         * >> 16 = (24位值 << 8) >> 16 = 24位值 >> 8，精确映射24位满幅到16位满幅。
         * 此前用 >> 12 相当于放大16倍，导致任何 >6.25% 满幅的信号全部饱和成32767。
         */
        for (int i = 0; i < wn_chunksize; i++) {
            int32_t v = raw_buffer[i] >> 16;
            pcm_buffer[i] = (v > 32767) ? 32767 : (v < -32767) ? -32767 : (int16_t)v;
        }

        /* 调试统计（降低频率避免日志刷屏） */
        debug_count++;
        if (debug_count % 300 == 0) {
            print_audio_stats(pcm_buffer, wn_chunksize);
        }

        /*
         * === 状态机 ===
         * 每帧直接送入检测器，模型内部维护状态累积。
         * 不累积缓冲区，不阻塞，始终保持 I2S DMA 正常读取。
         */
        switch (state) {

        /* ---- 阶段1: 唤醒词检测 ---- */
        case STATE_WAKE: {
            wakenet_state_t wake_res = wakenet->detect(wakenet_data, pcm_buffer);
            if (wake_res == WAKENET_DETECTED) {
                char *word = wakenet->get_word_name(wakenet_data, 1);
                ESP_LOGI(TAG, "✅ 唤醒: %s", word);

                /* 刷新I2S缓冲区：丢弃检测到唤醒词的瞬间积累的脏数据 */
                for (int flush_i = 0; flush_i < 5; flush_i++) {
                    i2s_mic_read_i32(raw_buffer, wn_chunksize);
                }

                wake_word_trigger_callback();  // 非阻塞LED闪烁

                /* 云端模式：进入录音状态 */
                if (s_audio_upload_cb != NULL && s_cloud_record_buf != NULL) {
                    state = STATE_CLOUD_RECORD;
                    s_cloud_record_count = 0;
                    ESP_LOGI(TAG, "🎙 云端录音模式");
                }
                /* 本地模式：进入命令词识别 */
                else if (multinet_ok && mn_data != NULL) {
                    state = STATE_COMMAND;
                    multinet->clean(mn_data);  // 重置Multinet状态
                    ESP_LOGI(TAG, "🔊 命令模式");
                }
            }
            break;
        }

        /* ---- 阶段2: 命令词检测 ---- */
        case STATE_COMMAND: {
            /* 非阻塞LED闪烁 */
            if (s_led_flash_count > 0) {
                s_led_flash_count--;
                led_set(s_led_flash_count % 2 == 1);
            }

            esp_mn_state_t mn_state = multinet->detect(mn_data, pcm_buffer);
            if (mn_state == ESP_MN_STATE_DETECTED) {
                esp_mn_results_t *res = multinet->get_results(mn_data);
                if (res->num > 0) {
                    ESP_LOGI(TAG, "✅ 命令: ID=%d \"%s\" 概率=%.3f",
                             res->command_id[0], res->string, res->prob[0]);
                    execute_command(res->command_id[0]);
                }
                multinet->clean(mn_data);
                /* 刷新I2S：clean()后丢弃脏帧，避免音频数据饱和（峰值=平均值=32767） */
                for (int flush_i = 0; flush_i < 5; flush_i++) {
                    i2s_mic_read_i32(raw_buffer, wn_chunksize);
                }
            } else if (mn_state == ESP_MN_STATE_TIMEOUT) {
                multinet->clean(mn_data);
            }
            break;
        }

        /* ---- 阶段3: 云端录音（唤醒后采集3秒PCM上传） ---- */
        case STATE_CLOUD_RECORD: {
            /* LED 反馈：录音期间持续闪烁 */
            if (s_led_flash_count > 0) {
                s_led_flash_count--;
                led_set(s_led_flash_count % 2 == 1);
            }

            if (s_cloud_record_count < CLOUD_RECORD_SAMPLES) {
                int remaining = CLOUD_RECORD_SAMPLES - s_cloud_record_count;
                int to_copy = (remaining < wn_chunksize) ? remaining : wn_chunksize;
                memcpy(s_cloud_record_buf + s_cloud_record_count,
                       pcm_buffer, to_copy * sizeof(int16_t));
                s_cloud_record_count += to_copy;
            } else {
                /* 录音完成，调回调上传 */
                ESP_LOGI(TAG, "🎙 云端录音完成: %d 采样 (%.1f 秒)",
                         s_cloud_record_count,
                         (float)s_cloud_record_count / CLOUD_SAMPLE_RATE);

                if (s_audio_upload_cb) {
                    s_audio_upload_cb(s_cloud_record_buf, s_cloud_record_count);
                }

                /* 刷新I2S缓冲区 */
                for (int flush_i = 0; flush_i < 5; flush_i++) {
                    i2s_mic_read_i32(raw_buffer, wn_chunksize);
                }

                s_cloud_record_count = 0;
                state = STATE_WAKE;
                ESP_LOGI(TAG, "🎙 录音上传完成，恢复唤醒检测");
            }
            break;
        }

        default:
            state = STATE_WAKE;
            break;
        }
    }

    /* ----- 清理 ----- */
cleanup_all:
    if (raw_buffer) free(raw_buffer);
    if (pcm_buffer) free(pcm_buffer);
    if (s_cloud_record_buf) free(s_cloud_record_buf);
    s_cloud_record_buf = NULL;
    wakenet->destroy(wakenet_data);
    if (multinet_ok) deinit_multinet(multinet, mn_data);
    print_memory_info("退出");
    vTaskDelete(NULL);
}
