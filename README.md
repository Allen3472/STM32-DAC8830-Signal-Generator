# STM32-DAC8830-Signal-Generator

基于 **STM32F103C8T6 + 16 位高速串行 DAC8830** 的多波形信号发生器，通过 **SPI / GPIO 寄存器级底层优化** 解决高频定时中断（TIM2）下的 HAL 库调用开销瓶颈，支持方波（占空比可调）、锯齿波、正弦波输出与 LCD1602 实时显控。

---

## 核心参数与功能

| 项目 | 指标 / 说明 |
| :--- | :--- |
| **主控与时钟** | STM32F103C8T6（`HSI/2 × 16 = 64 MHz` 系统主频） |
| **数模转换** | 16 位串行 **DAC8830**（SPI1 主机模式，16-bit 帧，MSB First） |
| **波形种类** | 方波 / 锯齿波 / 正弦波（`128` 点动态查表 `sin_table[128]`） |
| **频率范围** | `500 Hz ~ 2000 Hz`（步进 `100 Hz`） |
| **占空比范围** | 方波 `20% ~ 80%` 可调（`duty_point` 范围 `26 ~ 102`，步进 `6 / 128`） |
| **交互与显示** | 5 路独立按键（内部上拉）+ **LCD1602**（4 位并口模式）实时刷新参数 |
| **开发工具** | STM32CubeMX + Keil MDK-ARM |

频率动态调节通过更新 `TIM2` 自动重装寄存器实现：

$$\text{ARR} = \frac{64\text{ MHz}}{f_{\text{wave}} \times 128} - 1$$

---

## 系统框图

```mermaid
flowchart LR
    KEY["5 路独立按键\nPB0 / PA0~PA3"] --> MCU["STM32F103C8T6\n64 MHz"]
    MCU -->|"4-bit 并口\nPB8~PB13"| LCD["LCD1602\n波形 / 频率 / 占空比"]
    TIM2["TIM2 周期中断\n128 点/周期"] --> MCU
    MCU -->|"寄存器级高速 SPI1\nPA4/PA5/PA7"| DAC["DAC8830\n16-bit DAC"]
    DAC --> OUT["模拟波形输出\n示波器实测"]
```

---

## 核心性能优化：寄存器级高速 SPI

在最高频率 `2 kHz × 128 点 = 256 kHz` 的中断触发频率下（中断周期约 `3.9 μs`），使用标准 HAL 库 `HAL_SPI_Transmit` 与 `HAL_GPIO_WritePin` 会产生约 `20 μs` 开销，导致中断严重堵塞、主循环按键无法响应。

本项目在 `Core/Src/main.c` 中采用两项寄存器级优化，将单次数据写入耗时压缩至 **`0.5 μs` 以内**：

1. **直接拉满 SPI1 波特率分频**：
   ```c
   __HAL_SPI_DISABLE(&hspi1);
   SPI1->CR1 &= ~(7U << 3);   // BR[2:0] = 000 -> APB2(64MHz)/2 = 32MHz SCK
   __HAL_SPI_ENABLE(&hspi1);
   ```
2. **直写 `BRR/BSRR` 与 `SPI1->DR/SR`**：
   ```c
   void DAC8830_Write(uint16_t dat)
   {
       GPIOA->BRR = GPIO_PIN_4;            // CS = 0
       SPI1->DR = dat;                     // 写入 16-bit 采样值
       while (!(SPI1->SR & SPI_SR_TXE));   // 等待发送缓冲区空
       while (SPI1->SR & SPI_SR_BSY);      // 等待总线传输完成
       GPIOA->BSRR = GPIO_PIN_4;           // CS = 1
   }
   ```

> **时序提示**：`Core/Src/spi.c` 中 CubeMX 默认生成 `SPI_DATASIZE_16BIT`、`SPI_POLARITY_LOW`、`SPI_PHASE_2EDGE`；实际对接不同批次 DAC8830 模块时，请结合示波器与数据手册核对 `CPOL/CPHA`（如 Mode 0：`CPOL=0, CPHA=0`）以防波形畸变。

---

## 硬件引脚映射（实物 DAC8830 版）

| 外设 | 引脚 | 功能说明 |
| :--- | :--- | :--- |
| **DAC8830 (SPI1)** | `PA4` | 软件片选 `CS`（推挽输出，`BRR/BSRR` 直控） |
| | `PA5` | `SPI1_SCK` 串行时钟 |
| | `PA7` | `SPI1_MOSI` 串行数据 |
| **独立按键**（内部上拉） | `PB0` | 波形切换（Square → Sawtooth → Sine） |
| | `PA0` / `PA1` | 频率 `+100 Hz` / `-100 Hz` |
| | `PA2` / `PA3` | 方波占空比增加 / 减小 |
| **LCD1602 (4-bit)** | `PB8 ~ PB11` | 数据线 `D4 ~ D7` |
| | `PB12` / `PB13` | 控制线 `RS` / `EN` |

---

## 示波器实测波形（RIGOL DS1062C）

| 正弦波（`1.000 kHz`） | 方波（`1.102 kHz`，`50.0%` 占空比） |
| :---: | :---: |
| ![Sine 1kHz](docs/images/osc_sine_1khz.jpg) | ![Square 50%](docs/images/osc_square_50pct.jpg) |

| 方波（`1.303 kHz`，`82.3%` 占空比可调） | 锯齿波（`500.4 Hz`） |
| :---: | :---: |
| ![Square 82.3%](docs/images/osc_square_82pct.jpg) | ![Sawtooth 500Hz](docs/images/osc_sawtooth_500hz.jpg) |

---

## 仓库结构

```text
STM32-DAC8830-Signal-Generator/
├── bo2.ioc                         # STM32CubeMX 工程配置
├── Core/
│   ├── Inc/                        # 头文件（main.h, spi.h, tim.h, gpio.h, dma.h 等）
│   └── Src/
│       ├── main.c                  # 实物 DAC8830 固件（寄存器级高速 SPI + LCD1602 + 按键）
│       ├── spi.c / tim.c / gpio.c  # 外设初始化
│       └── ...
├── MDK-ARM/
│   ├── bo2.uvprojx / bo2.uvoptx    # Keil MDK 工程文件
│   └── startup_stm32f103xb.s       # 启动文件
└── simulation/
    └── proteus_dac0832/
        └── main.c                  # 早期 Proteus 仿真参考版（PA0~PA7 并口驱动 8 位 DAC0832）
```

---

## 构建与烧录说明

为保持仓库精简，未提交体积约 65 MB 的 ST 官方 `Drivers/` HAL 固件库及 Keil 编译输出文件：

1. 克隆本仓库后，使用 **STM32CubeMX** 打开根目录的 `bo2.ioc`，点击 **Generate Code** 自动重新生成 `Drivers/`（*注意保留 `Core/Src/main.c` 中 `USER CODE` 区域的业务逻辑*）。
2. 使用 **Keil MDK-ARM** 打开 `MDK-ARM/bo2.uvprojx`，完成编译并通过 ST-Link / J-Link 烧录到 STM32F103C8T6。
3. *注*：`simulation/proteus_dac0832/main.c` 仅作早期仿真对照（使用 `GPIOA->ODR` 8 位并口驱动 DAC0832），与实物 SPI 接线不同，请勿混用。

### 早期 Proteus 仿真原理图参考（DAC0832 并口版）

![Proteus Schematic](docs/images/proteus_schematic.png)
