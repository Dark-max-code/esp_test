# ESP32-S3 LED闪烁程序

## 项目简介

这是一个基于ESP-IDF框架的LED闪烁程序，用于ESP32-S3-N16R8开发板。程序使用GPIO18控制LED，实现每秒闪烁一次的效果。

## 项目结构

```
esp32s3_led_blink/
├── CMakeLists.txt      # 项目配置文件
├── main/
│   ├── CMakeLists.txt  # 组件配置文件
│   └── main.c          # 主程序文件
└── README.md           # 项目说明文件
```

## 硬件连接

- LED正极连接到GPIO18
- LED负极通过限流电阻连接到GND

## 编译和烧录

1. 确保ESP-IDF环境已正确配置
2. 进入项目目录
3. 运行以下命令：

```bash
# 配置项目
idf.py set-target esp32s3

# 编译项目
idf.py build

# 烧录到设备
idf.py flash

# 查看串口输出
idf.py monitor
```

## 代码说明

- `main.c`：实现了LED闪烁的核心逻辑
  - 配置GPIO18为输出模式
  - 在无限循环中交替点亮和熄灭LED
  - 每次状态切换后延时1秒

## 注意事项

- 确保使用正确的ESP32-S3开发板
- 如需更改LED引脚，修改`BLINK_GPIO`宏定义即可
- 如需更改闪烁频率，修改`vTaskDelay`的参数值
