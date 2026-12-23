# 环境监测与 MQTT 上报终端

**STM32F407VET6 · FreeRTOS · ESP32-C3 · ESP-IDF · Modbus RTU · MQTT**

面向实验室工位的温湿度、颗粒物与空气质量监测。F407 独立采集、显示和维护传感器状态，C3 负责联网。断网时本地任务可以继续工作。远端可切换屏幕页面，并通过回执确认主控已处理请求。

> 本仓库为重新实现的双端固件。当前已完成 Keil 与 ESP-IDF 编译、34 项主机端断言。实物接线、传感器寄存器映射、网络联调和 72 小时运行测试均待本版本上板验证。

```mermaid
flowchart LR
    A[AHT20] -->|I2C1 / CRC8| M[STM32F407]
    B[颗粒物仪表] <-->|RS485 / DMA / Modbus RTU| M
    M -->|SPI1 局部刷新| D[ST7735 TFT]
    M <-->|UART / CRC16| C[ESP32-C3]
    C <-->|Wi-Fi / MQTT QoS 1| S[MQTT Broker]
    S <--> P[MQTT 客户端]
```

## 三个值得关注的设计

- **采集结果如何判定有效？** [四个任务](stm32/station.c)通过互斥锁传递快照，耗时的外设操作放在锁外。各传感器独立计数，启动默认无效。采集失败时保留上次的值，连续三个采集周期失败清除对应有效位，成功一次恢复。上位机读数时同时检查有效位和失败计数。
- **串口如何恢复同步？** [公共协议](common/env.c)逐字节检查帧头、类型、长度和 CRC16。遇到坏帧从下一字节重新找帧头。主控每秒发一帧，C3 连续 5 秒未收到有效快照就上报链路离线。采集与常规 MQTT 上报周期约 5 秒，心跳独立于采集。
- **断网和换页如何处理？** [C3 网关](esp32c3/main/bridge.c)使用 MQTT 遗嘱、重连重订阅和限长发件箱。离线阶段只保留最新快照。页面切换由显示任务处理，屏幕写入流程结束后回传对应序号。回执不能证明屏幕物理显示正确。

## 无硬件快速验证

仓库根目录使用 GCC 编译公共模块。测试向量覆盖温湿度解码、失效与恢复、Modbus 差错、噪声、半帧、坏帧重同步和命令回执。测试输入均为构造数据。

```sh
gcc -std=c11 -Wall -Wextra -Werror -Icommon common/env.c tests/test_env.c -o env-test
./env-test
```

预期输出为 `PASS: 34 checks (AHT20, state, Modbus RTU, UART)`。Windows PowerShell 运行 `.\env-test.exe`。

## 从源码构建

### STM32F407

在 Keil µVision 5 中使用 Arm Compiler 6。安装 Keil.STM32F4xx_DFP 1.0.8 与 ARM.CMSIS 5.0.1。将下面的 Pack 根目录改成本机实际路径，运行后打开 [EnvStation.uvprojx](stm32/EnvStation.uvprojx) 并执行 Rebuild。

```powershell
.\stm32\prepare.ps1 -PackRoot 'C:\Keil_v5\ARM\PACK'
```

脚本只从已安装的 Pack 复制启动文件、CMSIS 和标准外设库至本地 vendor。工程使用复位默认的 16 MHz HSI。FreeRTOS Kernel 源码在 [rtos](stm32/rtos)，保留各文件原有 MIT 许可声明。

### ESP32-C3

使用 ESP-IDF 5.4.1 终端。建议 Windows 下将整个仓库克隆到纯英文路径，比如 `D:\work\stm32-env-mqtt`。

```sh
cd esp32c3
idf.py set-target esp32c3
idf.py menuconfig
idf.py build
```

在 **Environment station** 中填写自己的 Wi-Fi、设备 ID 和测试 Broker URI。默认凭据为空，未配置时程序只输出提示。仅在隔离实验网使用明文 MQTT。不要提交 sdkconfig、凭据、日志或带凭据的固件。

## 实物验收

先阅读 [接线、通信协议与回归清单](docs/bringup.md)。寄存器与屏幕参数按实际模块核对后再烧录。

| 模块 | 本版本验证状态 |
| --- | --- |
| 公共 C 代码 | GCC 严格告警编译，34 项断言通过 |
| STM32F407 | Keil AC6.7 链接并生成 HEX，0 错误，5 条警告来自 SPL 的 USART 和 SPI 源文件 |
| ESP32-C3 | ESP-IDF 5.4.1 使用占位网络配置编译并生成 BIN |
| 实物及长测 | 待验证，附 [CSV 采集工具](tools/capture.py) |

参考 [ESP-MQTT 编程指南](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32c3/api-reference/protocols/mqtt.html) 和 [STM32F407VE 产品文档](https://www.st.com/en/microcontrollers-microprocessors/stm32f407ve.html)。
