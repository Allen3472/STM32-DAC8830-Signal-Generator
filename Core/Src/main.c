/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Signal Generator Ultimate Complete Code (CPU Unlock Version)
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "dma.h"
#include "spi.h"
#include "tim.h"
#include "gpio.h"
#include <math.h>

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void); 
void Button_Init_Internal_PullUp(void); // 强开启内部上拉电阻

/* USER CODE BEGIN 0 */
// ========== 波形数据与参数 ==========
volatile uint8_t wave_type = 0;      // 波形类型:0=方波 1=锯齿波 2=正弦波
volatile uint8_t wave_index = 0;     // 波形索引 0~127
volatile uint16_t wave_freq = 1000;  // 波形频率,默认1kHz,范围500~2000
volatile uint8_t duty_point = 64;    // 方波占空比索引,默认64=50%,范围26~102

#define FREQ_STEP 100         // 频率步进:100Hz
#define DUTY_STEP 6           // 占空比步进

// 128点16位正弦表 数值范围0~65535
const uint16_t sin_table[128] = {
32768,34375,35977,37569,39147,40706,42242,43751,45229,46672,48076,49437,50751,52014,53222,54371,
55458,56479,57429,58306,59107,59829,60470,61027,61497,61879,62170,62369,62476,62491,62414,62245,
61985,61635,61197,60672,60061,59367,58591,57736,56806,55805,54737,53608,52423,51188,49909,48592,
47243,45868,44475,43070,41660,40251,38850,37463,36097,34758,33453,32186,30962,29787,28665,27600,
26597,25659,24788,23987,23257,22601,22019,21512,21081,20726,20447,20244,20117,20066,20091,20192,
20369,20620,20944,21340,21805,22338,22936,23597,24318,25097,25931,26816,27750,28727,29744,30795,
31873,32972,34085,35206,36327,37440,38537,39610,40652,41656,42616,43525,44377,45167,45889,46540,
47114,47608,48019,48345,48583,48732,48791,48760,48640,48430,48132,47747,47276,46721,46085,45370
};

// ========== 底层驱动函数 ==========
void delay_us(uint16_t us)
{
    volatile uint16_t i,j;
    for(i=0;i<us;i++)
        for(j=0;j<7;j++);
}

void DAC8830_Write(uint16_t dat)
{
    GPIOA->BRR = GPIO_PIN_4;                 // CS = 0
    SPI1->DR = dat;                          // 写入数据
    while(!(SPI1->SR & SPI_SR_TXE));         // 等待发送缓冲区空
    while(SPI1->SR & SPI_SR_BSY);            // 等待总线空闲
    GPIOA->BSRR = GPIO_PIN_4;                // CS = 1
}

// 强制开启按键引脚内部上拉电阻 (解决悬空引脚干扰问题)
void Button_Init_Internal_PullUp(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    
    // 确保时钟开启
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    
    // 配置 PA0~PA3 为内部上拉
    GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_PULLUP; 
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
    
    // 配置 PB0 为内部上拉
    GPIO_InitStruct.Pin = GPIO_PIN_0;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_PULLUP; 
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
}

// 5向按键状态机扫描 (支持只插部分按键，不卡死CPU)
uint8_t Key_Scan(void)
{
    static uint8_t key_up = 1; // 1表示按键已处于松开状态
    
    // 读取引脚状态 (0为按下，1为松开/悬空)
    uint8_t k1 = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0) == GPIO_PIN_RESET);
    uint8_t k2 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_RESET);
    uint8_t k3 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_1) == GPIO_PIN_RESET);
    uint8_t k4 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_2) == GPIO_PIN_RESET);
    uint8_t k5 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_3) == GPIO_PIN_RESET);
    
    // 如果之前是松开的，且现在检测到按下
    if (key_up && (k1 || k2 || k3 || k4 || k5))
    {
        HAL_Delay(20); // 软件消抖 20ms
        
        // 再次确认
        k1 = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0) == GPIO_PIN_RESET);
        k2 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_RESET);
        k3 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_1) == GPIO_PIN_RESET);
        k4 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_2) == GPIO_PIN_RESET);
        k5 = (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_3) == GPIO_PIN_RESET);
        
        if (k1 || k2 || k3 || k4 || k5)
        {
            key_up = 0; // 锁定！等手松开才能再触发
            
            if(k1) return 1; // PB0 切换波形
            if(k2) return 2; // PA0 频率+
            if(k3) return 3; // PA1 频率-
            if(k4) return 4; // PA2 占空比+
            if(k5) return 5; // PA3 占空比-
        }
    }
    // 如果所有按键都松开了
    else if (!k1 && !k2 && !k3 && !k4 && !k5)
    {
        key_up = 1; // 解锁
    }
    
    return 0; // 无有效按键事件
}

// 动态更新定时器频率
void Wave_UpdateFreq(void)
{
    uint32_t arr_val = 64000000UL / (wave_freq * 128) - 1;
    __HAL_TIM_SET_AUTORELOAD(&htim2, arr_val);
}

// ========== LCD1602 驱动 ==========
void LCD_Delay_us(uint32_t us)
{
    volatile uint32_t i;
    for(; us > 0; us--)
        for(i = 0; i < 8; i++);
}

void LCD_WriteCmd(uint8_t cmd)
{
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_RESET); // RS=0
    LCD_Delay_us(10);
    
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8,  (cmd & 0x10) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9,  (cmd & 0x20) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, (cmd & 0x40) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_11, (cmd & 0x80) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    LCD_Delay_us(10);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_SET);
    LCD_Delay_us(50);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_RESET);
    LCD_Delay_us(50);
    
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8,  (cmd & 0x01) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9,  (cmd & 0x02) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, (cmd & 0x04) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_11, (cmd & 0x08) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    LCD_Delay_us(10);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_SET);
    LCD_Delay_us(50);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_RESET);
    LCD_Delay_us(50);
    HAL_Delay(2);
}

void LCD_WriteData(uint8_t dat)
{
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET); // RS=1
    LCD_Delay_us(10);
    
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8,  (dat & 0x10) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9,  (dat & 0x20) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, (dat & 0x40) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_11, (dat & 0x80) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    LCD_Delay_us(10);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_SET);
    LCD_Delay_us(50);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_RESET);
    LCD_Delay_us(50);
    
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8,  (dat & 0x01) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_9,  (dat & 0x02) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, (dat & 0x04) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_11, (dat & 0x08) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    LCD_Delay_us(10);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_SET);
    LCD_Delay_us(50);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_RESET);
    LCD_Delay_us(50);
    HAL_Delay(1);
}

void LCD_Init(void)
{
    HAL_Delay(50);
    LCD_WriteCmd(0x33); HAL_Delay(10);
    LCD_WriteCmd(0x32); HAL_Delay(10);
    LCD_WriteCmd(0x28); HAL_Delay(5);
    LCD_WriteCmd(0x08); HAL_Delay(5);
    LCD_WriteCmd(0x01); HAL_Delay(10); // 清屏
    LCD_WriteCmd(0x06); HAL_Delay(5);
    LCD_WriteCmd(0x0C); HAL_Delay(5);
}

void LCD_SetCursor(uint8_t x, uint8_t y)
{
    uint8_t addr = (y == 0) ? (0x80 + x) : (0xC0 + x);
    LCD_WriteCmd(addr);
}

void LCD_ShowString(uint8_t x, uint8_t y, uint8_t *str)
{
    LCD_SetCursor(x, y);
    while(*str)
    {
        LCD_WriteData(*str++);
    }
}

void LCD_ShowNum(uint8_t x, uint8_t y, uint16_t num, uint8_t len)
{
    uint8_t i;
    uint16_t div = 1;
    LCD_SetCursor(x, y);
    for(i = 0; i < len - 1; i++) div *= 10;
    for(i = 0; i < len; i++)
    {
        LCD_WriteData('0' + (num / div) % 10);
        div /= 10;
    }
}
/* USER CODE END 0 */

int main(void)
{
  /* MCU Configuration--------------------------------------------------------*/
  HAL_Init();
  SystemClock_Config();
  
  MX_GPIO_Init();
  
  // 【关键调用】：强制开启按键引脚内部上拉电阻，无视悬空干扰
  Button_Init_Internal_PullUp(); 
  
  MX_DMA_Init();
  MX_SPI1_Init();
  MX_TIM2_Init();

  /* USER CODE BEGIN 2 */
  LCD_Init();
  Wave_UpdateFreq();
  
  // 显示初始界面
  LCD_ShowString(0, 0, (uint8_t*)"Wave:Square");
  LCD_ShowString(0, 1, (uint8_t*)"F:1000Hz D:50%");
  
  // =========================================================================
  // 【终极核心修复】：解除 CPU 死机问题，将 SPI 通信速度拉高到物理极限
  // 把耗时 20 微秒的慢速 SPI 强行压缩到 0.5 微秒内完成，让 CPU 有时间扫描按键！
  // =========================================================================
  __HAL_SPI_DISABLE(&hspi1);      // 先临时关闭 SPI1
  SPI1->CR1 &= ~(7U << 3);        // 将波特率位清零(000)，直接使用最高速的 2 分频
  __HAL_SPI_ENABLE(&hspi1);       // 重新开启极速版 SPI1
  
  // 开启高频定时器中断
  HAL_TIM_Base_Start_IT(&htim2); 
  /* USER CODE END 2 */

  /* Infinite loop */
  while (1)
  {
    /* USER CODE BEGIN 3 */
    uint8_t key_val = Key_Scan();
    
    if(key_val != 0)
    {
      switch(key_val)
      {
        case 1: // 切换波形
          wave_type++;
          if(wave_type >= 3) wave_type = 0;
          LCD_WriteCmd(0x01); // 清屏
          switch(wave_type)
          {
            case 0: LCD_ShowString(0, 0, (uint8_t*)"Wave:Square");   break;
            case 1: LCD_ShowString(0, 0, (uint8_t*)"Wave:Sawtooth"); break;
            case 2: LCD_ShowString(0, 0, (uint8_t*)"Wave:Sine");     break;
          }
          // 恢复参数显示
          LCD_ShowString(0, 1, (uint8_t*)"F:    Hz D:  %");
          LCD_ShowNum(2, 1, wave_freq, 4);
          LCD_ShowNum(11, 1, duty_point*100/128, 2);
          break;
          
        case 2: // 频率+
          if(wave_freq < 2000)
          {
            wave_freq += FREQ_STEP;
            Wave_UpdateFreq();
            LCD_ShowNum(2, 1, wave_freq, 4);
          }
          break;
          
        case 3: // 频率-
          if(wave_freq > 500)
          {
            wave_freq -= FREQ_STEP;
            Wave_UpdateFreq();
            LCD_ShowNum(2, 1, wave_freq, 4);
          }
          break;
          
        case 4: // 占空比+
          if(duty_point < 102) // 最大约80%
          {
            duty_point += DUTY_STEP;
            LCD_ShowNum(11, 1, duty_point*100/128, 2);
          }
          break;
          
        case 5: // 占空比-
          if(duty_point > 26) // 最小约20%
          {
            duty_point -= DUTY_STEP;
            LCD_ShowNum(11, 1, duty_point*100/128, 2);
          }
          break;
      }
    }
  }
  /* USER CODE END 3 */
}

void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI_DIV2;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL16;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
// 定时器高频中断回调 (波形生成核心)
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  uint16_t dac_val = 0;
  
  if(htim->Instance == TIM2)
  {
    wave_index++;
    if(wave_index >= 128) wave_index = 0;
    
    switch(wave_type)
    {
      case 0: // 方波:根据占空比输出满幅或0
        dac_val = (wave_index < duty_point) ? 65535 : 0;
        break;
      case 1: // 锯齿波:线性递增
        dac_val = (wave_index * 65535UL) / 127;
        break;
      case 2: // 正弦波:查表
        dac_val = sin_table[wave_index];
        break;
      default:
        dac_val = 0;
        break;
    }
    
    // 极速写入 DAC
    DAC8830_Write(dac_val);
  }
}
/* USER CODE END 4 */

void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}

#ifdef  USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
}
#endif /* USE_FULL_ASSERT */