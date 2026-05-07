/**
 * @file i2s_mic.c
 * @brief I2S麦克风驱动模块实现
 *
 * 使用ESP32-S3的I2S标准模式从MEMS麦克风（如INMP441）采集音频。
 * MEMS麦克风以I2S标准格式输出24位数据（左对齐在32位帧中），
 * 因此配置为32位数据位宽读取，后续由调用方右移12位得到16位PCM。
 *
 * 参考方案：xiaozhi-esp32 的 NoAudioCodecDuplex
 */
#include "i2s_mic.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

/* 日志标签 */
static const char *TAG = "I2S_MIC";

/* I2S接收通道句柄，对外声明为extern供其他模块使用 */
i2s_chan_handle_t rx_chan = NULL;

void i2s_mic_init(void) {
    /*
     * 配置I2S通道参数：
     * - I2S_NUM_0: 使用I2S控制器0
     * - I2S_ROLE_MASTER: 主模式，由ESP32提供SCK/WS时钟
     * - dma_desc_num=6: 6个DMA描述符（对应6个缓冲区块）
     * - dma_frame_num=240: 每个DMA块存放240帧（采样）
     * - auto_clear_after_cb: DMA传输完成后自动清除标志
     */
    i2s_chan_config_t chan_cfg = {
        .id = I2S_NUM_0,
        .role = I2S_ROLE_MASTER,
        .dma_desc_num = 6,        /* AUDIO_CODEC_DMA_DESC_NUM */
        .dma_frame_num = 240,     /* AUDIO_CODEC_DMA_FRAME_NUM */
        .auto_clear_after_cb = true,
        .auto_clear_before_cb = false,
        .intr_priority = 0,       /* 使用默认中断优先级 */
    };
    /* 创建I2S通道（仅接收，不发送，所以TX传NULL） */
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &rx_chan));

    /*
     * I2S标准模式配置：
     * - 32位数据位宽（MEMS麦克风输出24位数据在32位帧中）
     * - 单声道模式（只使用左声道槽位）
     * - bit_shift=true: 数据在BCLK第一个脉冲后移出（标准I2S格式）
     * - left_align=true: 数据左对齐（MSB在最高位）
     */
    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = {
            .data_bit_width = I2S_DATA_BIT_WIDTH_32BIT,
            .slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO,
            .slot_mode = I2S_SLOT_MODE_MONO,
            .slot_mask = I2S_STD_SLOT_LEFT,  /* 只使用左声道输入 */
            .ws_width = I2S_DATA_BIT_WIDTH_32BIT,
            .ws_pol = false,                  /* WS低电平=左声道 */
            .bit_shift = true,                /* 标准I2S格式：第一个数据位在（不是 在）SCK第2个边沿 */
            .left_align = true,               /* 数据左对齐 */
            .big_endian = false,
            .bit_order_lsb = false,           /* MSB优先 */
        },
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,          /* MEMS麦克风不需要MCLK */
            .bclk = I2S_SCK_PIN,              /* 位时钟引脚 */
            .ws = I2S_WS_PIN,                 /* 字选择（声道时钟）引脚 */
            .dout = I2S_GPIO_UNUSED,          /* 无音频输出 */
            .din = I2S_SD_PIN,                /* 音频数据输入引脚 */
            .invert_flags = {0},              /* 不反转任何时钟/数据信号 */
        },
    };
    /* 初始化I2S为标准模式，并启用通道 */
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx_chan, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(rx_chan));
    ESP_LOGI(TAG, "I2S麦克风初始化完成：%dHz，32位右移12位转16位PCM", SAMPLE_RATE);
}

esp_err_t i2s_mic_read_i32(int32_t *buffer, size_t samples) {
    /* 参数有效性检查 */
    if (rx_chan == NULL || buffer == NULL || samples == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t bytes_read = 0;
    /*
     * 阻塞读取samples个32位采样。
     * portMAX_DELAY表示数据不足时任务挂起等待，不消耗CPU。
     * I2S DMA中断自动将数据从DMA缓冲区拷贝到buffer。
     */
    esp_err_t ret = i2s_channel_read(rx_chan, buffer, samples * sizeof(int32_t), &bytes_read, portMAX_DELAY);
    /* 检查是否读到了预期的字节数 */
    if (ret != ESP_OK || bytes_read != samples * sizeof(int32_t)) {
        return ESP_FAIL;
    }
    return ESP_OK;
}
