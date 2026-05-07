# ESP32-S3 软件实现指南

## 一、EMQX 连接配置

### 1.1 连接参数

| 参数 | 值 |
|------|-----|
| Broker 地址 | `192.168.x.x`（运行云端服务的电脑局域网 IP） |
| 端口 | `1883` |
| 用户名/密码 | 无（EMQX 默认无认证） |
| Client ID | `esp32_s3_01`（自定义，需唯一） |
| Keep Alive | 60 秒 |

### 1.2 连接流程

```
1. WiFi 连接成功
2. 获取到 IP 地址
3. 初始化 MQTT 客户端
4. 连接 Broker
5. 连接成功后：
   ├── 订阅 Topic1: esp/{device_id}/command      (QoS 2)
   ├── 订阅 Topic2: esp/{device_id}/audio/down    (QoS 1)
   └── 发布状态:   esp/{device_id}/status         → {state:"idle"}
```

### 1.3 重连机制

- 断线后自动重连，间隔 3 秒递增（最多 30 秒）
- 重连后重新订阅所有 Topic
- 重连后立即上报一次当前状态

---

## 二、MQTT Topic 定义

### 2.1 Topic 总览

| Topic | 方向 | QoS | 说明 |
|-------|------|-----|------|
| `esp/{device_id}/status` | ESP → 云端 | 1 | 每 5 秒上报设备状态 |
| `esp/{device_id}/audio/up` | ESP → 云端 | 1 | 录音 PCM 数据（完整发送） |
| `esp/{device_id}/log` | ESP → 云端 | 0 | 调试日志（纯文本） |
| `esp/{device_id}/command` | 云端 → ESP | 2 | 控制指令（JSON） |
| `esp/{device_id}/audio/down` | 云端 → ESP | 1 | TTS 合成音频（WAV 格式） |

### 2.2 设备状态上报 (`esp/{id}/status`)

**发送时机**：连接成功后立即发一次，之后每 5 秒发一次，状态变化立即发一次。

**JSON 格式**：
```json
{
  "rssi": -65,
  "volume": 50,
  "ip": "192.168.1.42",
  "state": "idle",
  "online": true
}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `rssi` | int | WiFi 信号强度（dBm），范围 -100 ~ 0 |
| `volume` | int | 当前音量 0-100 |
| `ip` | string | ESP32 的局域网 IP 地址 |
| `state` | string | 当前状态：`idle`(待命) / `listening`(录音中) / `playing`(播放音乐) / `speaking`(播报TTS) |
| `online` | bool | 固定为 `true` |

### 2.3 音频上传 (`esp/{id}/audio/up`)

**唤醒后录音** → **一次性将所有音频数据发布到此 Topic**。

参数要求：

| 参数 | 值 |
|------|-----|
| 格式 | 裸 PCM（无文件头，纯数据） |
| 采样率 | 16kHz |
| 位深 | 16bit（小端序） |
| 声道 | 单声道 |
| 录音时长 | 3 秒 |
| 数据量 | 约 96KB（16000 × 2 × 3） |

**实现步骤**：
1. 唤醒后开始录音，将 PCM 数据暂存到内存缓冲区
2. 录音持续 3 秒后停止
3. 将整个缓冲区一次性 MQTT 发布到 `esp/{id}/audio/up`

### 2.4 下行控制指令 (`esp/{id}/command`)

**需要订阅**。云端发来的指令是 JSON 字符串：

```json
{"cmd": "play_music", "value": "https://xxx.mp3"}
{"cmd": "tts_speak", "value": "你好，我是语音助手"}
{"cmd": "stop", "value": ""}
{"cmd": "volume", "value": "70"}
{"cmd": "reboot", "value": ""}
```

| 指令 | value 含义 | ESP32 响应行为 |
|------|-----------|---------------|
| `play_music` | MP3 音频流 URL | 通过 HTTP 下载流式播放到 I2S 喇叭 |
| `tts_speak` | 要播报的文字（仅提示） | 等待 `audio/down` 的音频到来后播放 |
| `stop` | 空 | 停止 I2S 播放，恢复到 `idle` 状态 |
| `volume` | 0-100 数字字符串 | 调整 I2S 播放音量 |
| `reboot` | 空 | 调用 `esp_restart()` 重启 |

### 2.5 音频下发 (`esp/{id}/audio/down`)

**需要订阅**。云端 TTS 合成的音频数据：

| 参数 | 值 |
|------|-----|
| 格式 | WAV 文件（含标准 WAV 文件头） |
| 采样率 | 16kHz |
| 位深 | 16bit |
| 声道 | 单声道 |

**播放流程**：
1. 收到 `command: tts_speak` 后，将状态设为 `speaking`
2. 等待 `audio/down` 数据到达
3. 解析 WAV 头，跳过 44 字节头部，获取 PCM 数据
4. 将 PCM 数据送入 I2S 播放
5. 播放完毕 → 状态恢复为 `idle`
6. 上报状态更新

### 2.6 调试日志 (`esp/{id}/log`)

纯文本格式，用于调试阶段定位问题。

```
示例: "Audio recorded 96000 bytes, sent to cloud"
示例: "I2S play started, duration 3s"
示例: "WiFi reconnected, IP: 192.168.1.42"
```

---

## 三、ESP32 主流程状态机

### 3.1 状态定义

| 状态 | 含义 |
|------|------|
| `idle` | 待命状态，等待唤醒 |
| `listening` | 正在录音中 |
| `playing` | 正在播放音乐（HTTP Stream） |
| `speaking` | 正在播报 TTS |

### 3.2 状态转换

```
                    ┌──────────────────────────────────────┐
                    │           上电启动                    │
                    │              │                       │
                    │              ▼                       │
                    │      WiFi + MQTT 连接                │
                    │              │                       │
                    │              ▼                       │
                    │     ┌──────────────┐                 │
                    │     │    idle      │ ◄──────┐        │
                    │     └──────┬───────┘        │        │
                    │            │ 唤醒触发       │        │
                    │            ▼                │        │
                    │     ┌──────────────┐       │        │
                    │     │  listening   │       │        │
                    │     │ (录音3秒)    │       │        │
                    │     └──────┬───────┘       │        │
                    │            │ 录音完发布     │        │
                    │            ▼               │        │
                    │     ┌──────────────┐       │        │
                    │     │    idle      │       │        │
                    │     │ (等云端回复) │       │        │
                    │     └──────┬───────┘       │        │
                    │            │               │        │
                    │     ┌──────┴──────┐        │        │
                    │     │             │        │        │
                    │     ▼             ▼        │        │
                    │ ┌────────┐ ┌──────────┐   │        │
                    │ │playing │ │ speaking │   │        │
                    │ │(音乐)  │ │ (TTS)    │   │        │
                    │ └───┬────┘ └────┬─────┘   │        │
                    │     │           │         │        │
                    │     └─────┬─────┘         │        │
                    │           │ 播放完毕      │        │
                    │           └───────────────┘        │
                    └──────────────────────────────────────┘
```

### 3.3 关键逻辑

**录音触发条件**（二选一）：
1. ESP-SR 唤醒词检测到（如 "hi lexin"）
2. GPIO14 按键被按下

**录音完成后**：
1. 将 PCM 数据发布到 `esp/{id}/audio/up`
2. 状态回到 `idle`，等待云端回复

**收到云端回复后**：
1. 收到 `command: play_music` → 解析 URL → HTTP GET → 数据流送入 I2S → 状态设为 `playing`
2. 收到 `command: tts_speak` → 等待 `audio/down` 的音频数据 → 解析 WAV → 送入 I2S → 状态设为 `speaking`
3. 收到 `command: stop` → 立即停止 I2S → 回到 `idle`

---

## 四、数据格式详解

### 4.1 录音 PCM 格式

16kHz / 16bit / 单声道 / 小端序

```
字节 0-1:   第 1 个采样点（左声道）
字节 2-3:   第 2 个采样点
...
字节 95998-95999: 第 48000 个采样点（3 秒共 48000 个采样点）
总大小: 96000 字节
```

### 4.2 下发的 WAV 格式

```
偏移 0-3:     "RIFF" (4字节)
偏移 4-7:     文件大小-8 (4字节, 小端序)
偏移 8-11:    "WAVE" (4字节)
偏移 12-15:   "fmt " (4字节)
偏移 16-19:   16 (PCM格式描述块大小)
偏移 20-21:   1 (PCM格式)
偏移 22-23:   1 (单声道)
偏移 24-27:   16000 (采样率)
偏移 28-31:   32000 (字节率 = 16000*2)
偏移 32-33:   2 (块对齐 = 2)
偏移 34-35:   16 (位深)
偏移 36-39:   "data" (4字节)
偏移 40-43:   PCM数据长度 (4字节)
偏移 44:      PCM数据开始...
```

ESP32 收到后只需跳过前 44 字节，剩下的就是 PCM 数据，直接喂给 I2S 即可。

---

## 五、需使用的 ESP-IDF 组件

| 功能 | 使用的库/组件 |
|------|-------------|
| WiFi | `esp_wifi` / `esp_netif` |
| MQTT | `esp_mqtt` (esp-mqtt) |
| I2S 录音 | `driver/i2s_std.h` (I2S 标准模式) |
| I2S 播放 | `driver/i2s_std.h` (I2S 标准模式) |
| HTTP 流播放 | `esp_http_client` |
| 唤醒词 | `esp-sr` (esp-skainet) |
| JSON 解析 | `cJSON` |
| LED 控制 | `driver/gpio.h` |
| 按键检测 | `driver/gpio.h` |

### I2S 配置参数

**录音（INMP441）**：

| 参数 | 值 |
|------|-----|
| 模式 | I2S_COMM_MODE_RX |
| 采样率 | 16000 |
| 位深 | I2S_DATA_BIT_WIDTH_16BIT |
| 声道 | I2S_SLOT_MODE_MONO |
| 时钟 | 内部主时钟（I2S_MCLK_MULTIPLE_DEFAULT） |

**播放（MAX98357）**：

| 参数 | 值 |
|------|-----|
| 模式 | I2S_COMM_MODE_TX |
| 采样率 | 16000 |
| 位深 | I2S_DATA_BIT_WIDTH_16BIT |
| 声道 | I2S_SLOT_MODE_MONO |
| 时钟 | 内部主时钟 |

### 播放音量控制

通过软件调节 PCM 采样值实现：

```c
// 音量范围 0-100
int16_t adjust_volume(int16_t sample, int volume) {
    int32_t scaled = (int32_t)sample * volume / 100;
    if (scaled > 32767) scaled = 32767;
    if (scaled < -32768) scaled = -32768;
    return (int16_t)scaled;
}
```

---

## 六、内存管理

### 6.1 录音缓冲区

- 3 秒录音 = 48000 个采样点 × 2 字节 = **96KB**
- ESP32-S3 有 512KB SRAM，足够容纳
- 建议使用堆分配：`malloc(96000)`

### 6.2 MQTT 发布限制

- ESP-MQTT 默认最大消息大小约 **2KB**（可通过 `CONFIG_MQTT_BUFFER_SIZE` 调大）
- 96KB 的音频数据需要调整 MQTT 配置才能一次性发送
- 建议在 `menuconfig` 中设置：`Component config → ESP-MQTT → Buffer size: 102400`

### 6.3 TTS 音频播放

- 云端 TTS 回复通常 5-15 秒，约 160KB-480KB
- 由于是流式播放，不需要全部缓存，可以边收边播
- 收到 `audio/down` 数据后，解析出 PCM 即可送入 I2S 循环队列

---

## 七、验证步骤

### 7.1 第 1 步：验证 MQTT 连接

ESP32 串口输出应看到：
```
I (100) wifi: Connected to WiFi, IP: 192.168.1.42
I (200) mqtt: MQTT_EVENT_CONNECTED
I (200) mqtt: Subscribed to esp/esp32_s3_01/command
I (200) mqtt: Subscribed to esp/esp32_s3_01/audio/down
```

同时 EMQX 管理面板（`http://localhost:18083`）显示连接数为 **2**（云端 + ESP32）。

### 7.2 第 2 步：验证状态上报

在 EMQX 管理面板 → 工具 → 主题订阅 → 输入 `esp/esp32_s3_01/status`，应能看到每 5 秒一条 JSON。

### 7.3 第 3 步：验证语音播报

在网页前端（`http://localhost:5173`）→ 设备控制台 → 选择设备 → 输入文字发送。ESP32 应能通过 I2S 喇叭播报回复。

### 7.4 第 4 步：验证语音识别完整链路

按下唤醒按键 → ESP32 开始录音 → 录音完成后发布到云端 → 云端 ASR + 豆包处理 → TTS 音频下发 → ESP32 播放。
