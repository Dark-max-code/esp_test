# ESP32-S3 智能语音控制系统

## 项目简介

这是一个基于 ESP-IDF 框架的智能语音控制系统，用于 ESP32-S3-N16R8 开发板。系统支持**云端模式**和**本地模式**两种工作方式：

- **云端模式**：唤醒词触发 → 录音上传 → 云端语音识别 → 执行指令
- **本地模式**：唤醒词触发 → 本地命令词识别 → 执行指令

唤醒词：**"你好小智"**

## 主要功能

- ✅ 语音唤醒检测（基于 ESP-SR 框架）
- ✅ WiFi 连接与管理
- ✅ MQTT 客户端（连接云端 EMQX Broker）
- ✅ I2S 麦克风音频采集
- ✅ I2S 喇叭音频播放
- ✅ LED 指示灯控制
- ✅ 双模式智能切换

## 项目结构

```
基于esp32s3的智能语音控制系统/
├── CMakeLists.txt          # 项目配置文件
├── sdkconfig               # SDK 配置文件
├── main/
│   ├── CMakeLists.txt      # 组件配置文件
│   ├── main.c              # 主程序入口
│   ├── led_control.c/h     # LED 控制模块
│   ├── i2s_mic.c/h         # I2S 麦克风驱动
│   ├── i2s_spk.c/h         # I2S 喇叭驱动
│   ├── wake_word_detector.c/h  # 语音唤醒检测
│   ├── wifi_app.c/h        # WiFi 应用模块
│   ├── mqtt_app.c/h        # MQTT 客户端模块
│   ├── audio_data.c/h      # 音频数据处理
│   └── memory_utils.c/h    # 内存工具函数
├── components/
│   └── esp-sr/             # ESP 语音识别框架
└── README.md               # 项目说明文件
```

## 硬件连接

| 设备 | ESP32-S3 引脚 | 说明 |
|------|--------------|------|
| LED 正极 | GPIO18 | 控制指示灯 |
| LED 负极 | GND (通过限流电阻) | - |
| 麦克风 SCK | GPIO47 | I2S 时钟 |
| 麦克风 WS | GPIO17 | I2S 帧同步 |
| 麦克风 DATA | GPIO18 | I2S 数据输入 |
| 喇叭 SCK | GPIO12 | I2S 时钟 |
| 喇叭 WS | GPIO11 | I2S 帧同步 |
| 喇叭 DATA | GPIO10 | I2S 数据输出 |

## 编译和烧录

1. 确保 ESP-IDF 环境已正确配置（推荐 v5.x）
2. 进入项目目录
3. 运行以下命令：

```bash
# 配置项目目标
idf.py set-target esp32s3

# 配置 WiFi 和 MQTT 参数（可选）
idf.py menuconfig

# 编译项目
idf.py build

# 烧录到设备
idf.py flash

# 查看串口输出
idf.py monitor
```

## 配置说明

在 `idf.py menuconfig` 中可配置：

- **WiFi 配置**：`Example Configuration > WiFi SSID` 和 `WiFi Password`
- **MQTT 配置**：`Example Configuration > MQTT Broker URL`、`MQTT Topic` 等

## 工作流程

```
系统启动
    │
    ├─→ 检测 PSRAM
    ├─→ 初始化 LED、麦克风、喇叭
    ├─→ 连接 WiFi
    │       │
    │       ├─ 成功 ─→ 启动 MQTT → 注册云端回调 → 云端模式
    │       │
    │       └─ 失败 ─→ 本地命令词模式
    │
    └─→ 启动语音唤醒检测任务
            │
            ├─ 检测到唤醒词 "你好小智"
            │       │
            │       ├─ 云端模式：录音 3 秒 → 上传云端 → 等待指令
            │       │
            │       └─ 本地模式：录音 → 命令词识别 → 执行本地指令
```

## 双模式切换说明

默认启用云端模式。如需切换到纯本地模式，注释掉 `main.c` 中以下代码：

```c
wake_word_set_audio_upload_callback(mqtt_app_publish_audio);
```

## 注意事项

- 确保使用 ESP32-S3-N16R8 开发板（支持 PSRAM）
- 首次烧录需要完整擦除 flash
- 建议使用外部天线以获得更好的 WiFi 信号
- 如需修改唤醒词，需更换模型文件并重新编译