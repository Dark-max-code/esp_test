# PSRAM 配置与内存优化指南

## 一、重要：在编译前需要配置 PSRAM

### 第一步：运行 menuconfig

```bash
idf.py menuconfig
```

### 第二步：启用 PSRAM 支持

在 menuconfig 中导航到：

```
Component config → ESP PSRAM → Support for external, SPI-connected RAM
```

确保此选项 **已启用**（按 `Y` 键）

### 第三步：配置 PSRAM 选项（可选但推荐）

在同一菜单下，建议启用以下选项：

- **Allow .bss segment placed in external RAM** - 如果有大的全局数组
- **Enable SPIRAM hardware workaround** - 提高稳定性

### 第四步：保存并退出

按 `S` 保存配置，按 `Q` 退出

---

## 二、代码已完成的优化

### 2.1 PSRAM 内存管理
✅ 自动检测 PSRAM 是否可用
✅ 优先从 PSRAM 分配内存（使用 heap_caps_malloc + MALLOC_CAP_SPIRAM）
✅ 如果 PSRAM 不可用，自动回退到内部 SRAM
✅ 详细的内存分配日志

### 2.2 内存碎片化诊断
✅ `heap_caps_get_largest_free_block()` - 检测最大连续内存块
✅ 定期内存状态监控
✅ 内存分配前检查是否有足够连续内存
✅ 关键节点打印内存快照（启动、初始化前后、唤醒词检测时）

### 2.3 任务栈监控
✅ 使用 `uxTaskGetStackHighWaterMark()` 监控栈使用情况
✅ 栈空间不足时发出警告
✅ 任务启动时打印初始栈状态

---

## 三、验证配置

编译并烧录后，查看串口日志，应该会看到：

```
I (xxxx) VOICE_LED: Voice LED Control System Start
I (xxxx) VOICE_LED: ✅ PSRAM检测成功，大小: xxxx KB
I (xxxx) VOICE_LED: 当前空闲堆内存: xxxx KB, 空闲PSRAM: xxxx KB
I (xxxx) VOICE_LED: ===== 启动时内存状态 =====
I (xxxx) VOICE_LED: 总空闲内存: xxxx KB (历史最低: xxxx KB)
I (xxxx) VOICE_LED: PSRAM - 空闲: xxxx KB, 最大连续块: xxxx KB
I (xxxx) VOICE_LED: SRAM  - 空闲: xxxx KB, 最大连续块: xxxx KB
...
I (xxxx) VOICE_LED: ✅ 从PSRAM分配 xxxx 字节成功
```

---

## 四、内存碎片化问题排查

### 4.1 如果看到内存不足警告

日志中出现类似：
```
E (xxxx) VOICE_LED: ❌ 没有足够连续内存！最大连续块: xx KB, 需要: xx KB
```

### 4.2 解决方法

1. **减少动态分配** - 代码已准备静态缓冲区宏
2. **增加 PSRAM 配置** - 启用更多 PSRAM 功能
3. **检查内存泄漏** - 观察历史最低内存是否持续下降

### 4.3 menuconfig 中进一步优化

导航到：
```
Component config → Heap memory debugging
```
可以启用：
- **Heap corruption detection** - 堆损坏检测
- **Light impact heap tracing** - 轻量级堆追踪

---

## 五、如果没有 PSRAM

代码也能正常工作，会自动使用内部 SRAM，只会看到警告信息：

```
W (xxxx) VOICE_LED: ⚠️  PSRAM未检测到，将使用内部SRAM
```

---

## 六、日志说明

代码会在以下关键节点打印内存状态：
1. 系统启动时
2. 语音任务初始化前
3. 语音任务初始化后
4. 每次检测到唤醒词时
5. 任务退出前（如果发生）

这些信息对于诊断内存问题非常重要！
