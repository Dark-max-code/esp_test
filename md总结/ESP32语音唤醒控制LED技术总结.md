# ESP32 语音唤醒控制LED灯项目技术总结

## 1. 项目概述

### 1.1 项目背景与目标

本项目基于 ESP32-S3 芯片实现了一个语音唤醒词检测系统，通过检测用户说出的唤醒词"你好小智"来控制 LED 灯的开关。项目采用了 Espressif 提供的语音识别框架（ESP-SR），实现了低功耗、离线的语音唤醒功能。

### 1.2 系统架构图

```
┌─────────────────────────────────────────────────────────────────┐
│                         系统架构                                  │
├─────────────────────────────────────────────────────────────────┤
│                                                                 │
│   ┌──────────────┐    ┌──────────────┐    ┌──────────────┐     │
│   │   麦克风模块   │───▶│   I2S 接口    │───▶│  语音处理任务  │     │
│   │  (INMP441)   │    │  (I2S_NUM_0)  │    │voice_control │     │
│   └──────────────┘    └──────────────┘    │    _task     │     │
│                                           └───────┬──────┘     │
│                                                   │             │
│                                                   ▼             │
│   ┌──────────────┐    ┌──────────────┐    ┌──────────────┐     │
│   │   LED 灯模块   │◀───│  GPIO 控制   │◀───│   唤醒词检测   │     │
│   │  (GPIO_18)   │    │              │    │   (Wakenet)   │     │
│   └──────────────┘    └──────────────┘    └──────────────┘     │
│                                                   │             │
│                                                   ▼             │
│                                           ┌──────────────┐     │
│                                           │  模型推理回调   │     │
│                                           │wake_word_trig │     │
│                                           │ger_callback   │     │
│                                           └──────────────┘     │
└─────────────────────────────────────────────────────────────────┘
```

### 1.3 硬件配置

| 硬件组件 | 型号/参数 | GPIO引脚 |
|---------|----------|---------|
| 主控芯片 | ESP32-S3 | - |
| 麦克风 | INMP441 I2S 输出 | SCK=5, WS=4, SD=6 |
| LED灯 | GPIO输出 | GPIO_18 |
| 采样率 | 16000 Hz | - |
| 数据位宽 | 32位 (I2S) → 16位 (PCM) | 右移12位转换 |

## 2. 模块详解

### 2.1 主程序入口 (main.c)

```c
void app_main(void) {
    ESP_LOGI(TAG, "=== 语音LED控制系统 ===");

    // 1. 检测PSRAM
    psram_init();
    print_memory_info("系统启动");

    // 2. 初始化硬件
    led_init();
    i2s_mic_init();

    // 3. 启动语音控制任务（独立唤醒词模式）
    BaseType_t task_ret = xTaskCreatePinnedToCore(
        voice_control_task,
        "voice_ctrl",
         8192,
        NULL,
        5,
        NULL,
        1
    );

    if (task_ret == pdPASS) {
        ESP_LOGI(TAG, "语音控制任务创建成功");
    } else {
        ESP_LOGE(TAG, "语音控制任务创建失败！");
    }

    ESP_LOGI(TAG, "系统就绪 - 说\"你好小智\"");
}
```

**【知识点】任务创建参数解析**
- `8192`: 任务栈大小（字节）
- `5`: 任务优先级
- `1`: 任务绑定的CPU核心（ESP32-S3双核）
- `PinnedToCore`: 确保任务始终在指定核心运行，提高实时性

### 2.2 I2S 麦克风模块 (i2s_mic.c / i2s_mic.h)

```c
#define I2S_WS_PIN  GPIO_NUM_4
#define I2S_SCK_PIN GPIO_NUM_5
#define I2S_SD_PIN  GPIO_NUM_6
#define SAMPLE_RATE 16000
```

**I2S 配置参数：**

| 参数 | 值 | 说明 |
|-----|-----|-----|
| 角色 | Master | ESP32作为主机 |
| 数据位宽 | 32bit | I2S接收的原始数据宽度 |
| 声道模式 | Mono | 单声道 |
| 采样率 | 16000 Hz | 语音识别标准采样率 |
| DMA描述符数 | 6 | DMA缓冲区数量 |
| DMA帧数 | 240 | 每帧采样点数 |

**【知识点】I2S 数据格式**
```c
// 32位转16位PCM的关键转换
int32_t value = raw_buffer[i] >> 12;  // 右移12位
pcm_buffer[i] = clamp(value, INT16_MIN, INT16_MAX);
```
- 原始I2S数据为32位，唤醒词模型需要16位PCM
- 右移12位是因为麦克风输出数据的高16位有效

### 2.3 唤醒词检测模块 (wake_word_detector.c)

**唤醒词检测流程：**

```
┌─────────────────────────────────────────────────────────┐
│                  唤醒词检测主循环                         │
├─────────────────────────────────────────────────────────┤
│                                                         │
│   ┌─────────┐    ┌─────────┐    ┌─────────┐            │
│   │ 读取I2S │───▶│ 32位转  │───▶│ 唤醒词  │            │
│   │ 原始音频 │    │ 16位PCM │    │  检测   │            │
│   └─────────┘    └─────────┘    └────┬────┘            │
│                                      │                  │
│                               ┌──────┴──────┐           │
│                               │ 检测结果     │           │
│                               └──────┬──────┘           │
│                              匹配/未匹配 │                  │
│                               ┌──────┴──────┐           │
│                               ▼              ▼           │
│                          ┌────────┐      ┌──────┐       │
│                          │触发回调│      │继续循环│       │
│                          │led_tog│      │       │       │
│                          │  gle()│      │       │       │
│                          └────────┘      └──────┘       │
└─────────────────────────────────────────────────────────┘
```

**关键代码解析：**

```c
// Step 1: 初始化模型分区
srmodel_list_t *models = esp_srmodel_init("model");

// Step 2: 查找唤醒词模型（wn前缀）
char *wn_model = esp_srmodel_filter(models, ESP_WN_PREFIX, NULL);

// Step 3: 创建Wakenet检测器（独立模式，不使用AFE）
const esp_wn_iface_t *wakenet = esp_wn_handle_from_name(wn_model);
model_iface_data_t *wakenet_data = wakenet->create(wn_model, DET_MODE_95);

// Step 4: 主检测循环
while (1) {
    // 读取32位原始音频
    i2s_mic_read_i32(raw_buffer, wn_chunksize);
    
    // 转换为16位PCM
    for (int i = 0; i < wn_chunksize; i++) {
        pcm_buffer[i] = raw_buffer[i] >> 12;
    }
    
    // 执行唤醒词检测
    wakenet_state_t detect_res = wakenet->detect(wakenet_data, pcm_buffer);
    if (detect_res == WAKENET_DETECTED) {
        wake_word_trigger_callback();  // 触发LED翻转
        wakenet->clean(wakenet_data);
    }
}
```

**【知识点】DET_MODE_95**
- 95%置信度模式
- 平衡了灵敏度和误触发率
- 适合低功耗离线应用场景

### 2.4 LED 控制模块 (led_control.c / led_control.h)

```c
#define LED_PIN GPIO_NUM_18

void led_toggle(void) {
    s_led_state = !s_led_state;
    gpio_set_level(LED_PIN, s_led_state ? 1 : 0);
}
```

**【知识点】GPIO电平说明**
- LED低电平点亮（GPIO输出1时LED熄灭，输出0时点亮）
- 初始化时设置GPIO为高电平，LED默认关闭

### 2.5 内存管理模块 (memory_utils.c)

```c
void psram_init(void) {
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    if (free_psram > 0) {
        ESP_LOGI(TAG, "✅ PSRAM检测成功");
    }
}
```

**【知识点】ESP32-S3 内存架构**
- **PSRAM**: 外部SPIRAM，用于存储大缓冲区（如音频数据）
- **SRAM**: 内部RAM，速度快但容量小
- 使用 `MALLOC_CAP_SPIRAM` 优先从PSRAM分配内存

## 3. 数据流分析

```
麦克风(INMP441)
     │
     │ I2S 32bit/16KHz
     ▼
┌─────────────┐
│  I2S_RX     │
│  DMA缓冲区   │
└──────┬──────┘
       │ 读取32位原始数据
       ▼
┌─────────────┐     右移12位      ┌─────────────┐
│ raw_buffer  │ ───────────────▶ │ pcm_buffer  │
│ (int32_t[]) │                  │ (int16_t[]) │
└──────┬──────┘                  └──────┬──────┘
       │                              │
       │ 提取音频块                    │ 唤醒词检测
       ▼                              ▼
┌─────────────┐                ┌─────────────┐
│  Wakenet    │                │  Wakenet    │
│  推理引擎   │                │  detect()   │
└─────────────┘                └──────┬──────┘
                                     │
                          检测到"你好小智"
                                     │
                                     ▼
                            ┌─────────────┐
                            │ led_toggle()│
                            │ LED开关切换  │
                            └─────────────┘
```

## 4. 文件结构

```
esp_test/
├── main/
│   ├── main.c              # 主入口
│   ├── main.h               # 主头文件
│   ├── CMakeLists.txt       # 组件构建配置
│   ├── i2s_mic.c/h          # I2S麦克风驱动
│   ├── led_control.c/h      # LED控制驱动
│   ├── wake_word_detector.c/h  # 唤醒词检测
│   ├── memory_utils.c/h     # 内存管理工具
│   └── idf_component.yml    # IDF组件清单
├── srmodel/                 # 唤醒词模型
│   └── wn9_nihaoxiaozhi_tts/
│       ├── _MODEL_INFO_     # 模型信息
│       ├── wn9_index        # 模型索引
│       └── wn9_data         # 模型权重
├── partitions.csv           # 分区表
├── sdkconfig               # ESP-IDF配置
└── CMakeLists.txt          # 项目构建配置
```

## 5. 关键技术点

### 5.1 唤醒词检测原理

| 概念 | 说明 |
|-----|-----|
| Wakenet | Espressif提供的神经网络唤醒词检测模型 |
| 独立模式 | 不依赖AFE（Audio Front-End），降低资源占用 |
| 模型格式 | 离线部署在model分区 |
| 检测阈值 | 95%置信度（DET_MODE_95）|

### 5.2 音频处理流程

1. **I2S采集**: 32位有符号整数，采样率16kHz
2. **格式转换**: 右移12位转换为16位PCM
3. **模型推理**: Wakenet进行唤醒词匹配
4. **回调触发**: 检测成功后调用 `wake_word_trigger_callback()`

### 5.3 内存优化

- 使用DMA（Direct Memory Access）减少CPU占用
- 双缓冲区设计：raw_buffer（32位）+ pcm_buffer（16位）
- 优先从PSRAM分配大缓冲区
- 定期检查任务栈水位（每1000次循环）

## 6. 学习要点总结

| 知识点 | 内容 |
|-------|------|
| ESP-IDF | 基于FreeRTOS的嵌入式开发框架 |
| I2S协议 | 数字音频传输协议，支持麦克风等外设 |
| 神经网络推理 | 在嵌入式设备上运行轻量级AI模型 |
| DMA传输 | 直接内存访问，减少CPU干预 |
| GPIO控制 | 通用输入输出，控制外设 |
| 内存管理 | PSRAM/SRAM的区分与合理使用 |

## 7. 系统启动时序

```
系统启动
    │
    ▼
psram_init() ─── 检测PSRAM可用性
    │
    ▼
print_memory_info() ─── 打印内存信息
    │
    ▼
led_init() ─── 初始化LED GPIO
    │
    ▼
i2s_mic_init() ─── 初始化I2S麦克风
    │
    ▼
xTaskCreatePinnedToCore() ─── 创建语音控制任务
    │
    ▼
esp_srmodel_init() ─── 加载模型分区
    │
    ▼
esp_srmodel_filter() ─── 查找唤醒词模型
    │
    ▼
wakenet->create() ─── 创建检测器实例
    │
    ▼
I2S暖机(10帧) ─── 稳定I2S读数
    │
    ▼
进入主循环 ─── 持续检测唤醒词
```

## 8. 潜在优化方向

1. **功耗优化**: 增加空闲检测，无音频时降低采样率
2. **识别更多命令词**: 从唤醒词扩展到命令词识别
3. **反馈机制**: 添加语音反馈或LED闪烁模式
4. **噪声抑制**: 在复杂环境下添加音频预处理
5. **Wi-Fi扩展**: 通过MQTT实现远程控制