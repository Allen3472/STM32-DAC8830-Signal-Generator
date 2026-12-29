/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Signal Generator Ultimate Complete Code (Proteus Optimized)
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "tim.h"
#include <math.h>

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void); 
void MX_GPIO_Init_Custom(void);

/* USER CODE BEGIN 0 */
// ========== 波形数据与参数 ==========
volatile uint8_t wave_type = 0;      // 波形类型:0=方波 1=锯齿波 2=正弦波
volatile uint8_t wave_index = 0;     // 波形索引 0~127
volatile uint16_t wave_freq = 1000;  // 波形频率,默认1kHz,范围500~2000
volatile uint8_t duty_point = 64;    // 方波占空比索引,默认64=50%,范围26~102

#define FREQ_STEP 100         
#define DUTY_STEP 6           

// 8位数组：匹配仿真图中的 DAC0832 (8位DAC，最大值255)
uint8_t sin_table[128];

// ========== LCD1602 8位并口驱动 (匹配仿真图) ==========
#define LCD_RS_SET   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_15, GPIO_PIN_SET)
#define LCD_RS_CLR   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_15, GPIO_PIN_RESET)
#define LCD_RW_SET   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_SET)
#define LCD_RW_CLR   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_RESET)
#define LCD_EN_SET   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_11, GPIO_PIN_SET)
#define LCD_EN_CLR   HAL_GPIO_WritePin(GPIOA, GPIO_PIN_11, GPIO_PIN_RESET)

void LCD_Delay_us(uint32_t us)
{
    volatile uint32_t i;
    for(; us > 0; us--) for(i = 0; i < 8; i++);
}

void LCD_WriteCmd(uint8_t cmd)
{
    LCD_RS_CLR;
    LCD_RW_CLR;
    // 数据线直接映射在PB0-PB7，保留PB高8位状态
    GPIOB->ODR = (GPIOB->ODR & 0xFF00) | cmd; 
    LCD_Delay_us(10);
    LCD_EN_SET;
    LCD_Delay_us(50);
    LCD_EN_CLR;
    HAL_Delay(2);
}

void LCD_WriteData(uint8_t dat)
{
    LCD_RS_SET;
    LCD_RW_CLR;
    // 数据线直接映射在PB0-PB7
    GPIOB->ODR = (GPIOB->ODR & 0xFF00) | dat; 
    LCD_Delay_us(10);
    LCD_EN_SET;
    LCD_Delay_us(50);
    LCD_EN_CLR;
    LCD_Delay_us(50);
}

void LCD_Init(void)
{
    HAL_Delay(50);
    LCD_WriteCmd(0x38); // 8位数据接口，两行显示，5x8点阵
    HAL_Delay(5);
    LCD_WriteCmd(0x0C); // 显示开，光标关
    LCD_WriteCmd(0x06); // 地址自动加1
    LCD_WriteCmd(0x01); // 清屏
    HAL_Delay(5);
}

void LCD_SetCursor(uint8_t x, uint8_t y)
{
    uint8_t addr = (y == 0) ? (0x80 + x) : (0xC0 + x);
    LCD_WriteCmd(addr);
}

void LCD_ShowString(uint8_t x, uint8_t y, uint8_t *str)
{
    LCD_SetCursor(x, y);
    while(*str) LCD_WriteData(*str++);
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

// ========== 5向按键状态机扫描 (专门针对 Proteus 仿真优化) ==========
uint8_t Key_Scan(void)
{
    static uint8_t key_up = 1; 
    
    // 匹配仿真图引脚 PB10 ~ PB14
    uint8_t k_freq_p = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_10) == GPIO_PIN_RESET);
    uint8_t k_freq_m = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_11) == GPIO_PIN_RESET);
    uint8_t k_wave   = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_12) == GPIO_PIN_RESET);
    uint8_t k_duty_p = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_13) == GPIO_PIN_RESET);
    uint8_t k_duty_m = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_14) == GPIO_PIN_RESET);
    
    if (key_up && (k_wave || k_freq_p || k_freq_m || k_duty_p || k_duty_m))
    {
        // 【关键修复点】：将真实的20ms消抖改为2ms，防止Proteus仿真卡顿漏检
        HAL_Delay(2); 
        
        k_freq_p = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_10) == GPIO_PIN_RESET);
        k_freq_m = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_11) == GPIO_PIN_RESET);
        k_wave   = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_12) == GPIO_PIN_RESET);
        k_duty_p = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_13) == GPIO_PIN_RESET);
        k_duty_m = (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_14) == GPIO_PIN_RESET);
        
        if (k_wave || k_freq_p || k_freq_m || k_duty_p || k_duty_m)
        {
            key_up = 0; // 锁定按键，必须松开才能再次触发
            if(k_wave)   return 1; 
            if(k_freq_p) return 2; 
            if(k_freq_m) return 3; 
            if(k_duty_p) return 4; 
            if(k_duty_m) return 5; 
        }
    }
    else if (!k_wave && !k_freq_p && !k_freq_m && !k_duty_p && !k_duty_m)
    {
        key_up = 1; // 所有按键松开，解锁
    }
    return 0; 
}

void Wave_UpdateFreq(void)
{
    uint32_t arr_val = 64000000UL / (wave_freq * 128) - 1;
    __HAL_TIM_SET_AUTORELOAD(&htim2, arr_val);
}

// ========== 匹配硬件环境的完全定制 GPIO 初始化 ==========
void MX_GPIO_Init_Custom(void) {
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    // 因为用到了PA15引脚（仿真图中的RS），在真实STM32中需要关闭JTAG才能当普通IO用
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_AFIO_REMAP_SWJ_NOJTAG();

    // 1. 初始化DAC数据引脚(PA0~PA7) 和 LCD控制引脚(PA11, PA12, PA15) -> 极速推挽输出
    GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|
                          GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_6|GPIO_PIN_7|
                          GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_15;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    // 2. 初始化LCD数据引脚(PB0~PB7) -> 极速推挽输出
    GPIO_InitStruct.Pin = GPIO_PIN_0|GPIO_PIN_1|GPIO_PIN_2|GPIO_PIN_3|
                          GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_6|GPIO_PIN_7;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    // 3. 初始化按键引脚(PB10~PB14) -> 上拉输入
    GPIO_InitStruct.Pin = GPIO_PIN_10|GPIO_PIN_11|GPIO_PIN_12|GPIO_PIN_13|GPIO_PIN_14;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
}
/* USER CODE END 0 */

int main(void)
{
  HAL_Init();
  SystemClock_Config();
  
  MX_GPIO_Init_Custom(); // 替换为我们专门编写的GPIO初始化
  MX_TIM2_Init();        // 只保留TIM2初始化即可

  /* USER CODE BEGIN 2 */
  
  // 动态生成完美正弦波表，映射到 0~255 之间，用于8位DAC0832
  for(int i = 0; i < 128; i++)
  {
      sin_table[i] = (uint8_t)(127.5 * sin(2.0 * 3.1415926535 * i / 128.0) + 127.5);
  }

  LCD_Init();
  Wave_UpdateFreq();
  
  LCD_ShowString(0, 0, (uint8_t*)"Wave:Square");
  LCD_ShowString(0, 1, (uint8_t*)"F:1000Hz D:50%");
  
  HAL_TIM_Base_Start_IT(&htim2); // 开启高频定时器，开始吐波形
  /* USER CODE END 2 */

  while (1)
  {
    /* USER CODE BEGIN 3 */
    uint8_t key_val = Key_Scan();
    
    if(key_val != 0)
    {
      switch(key_val)
      {
        case 1: // PB12 (波形切换)
          wave_type++;
          if(wave_type >= 3) wave_type = 0;
          LCD_WriteCmd(0x01); 
          switch(wave_type)
          {
            case 0: LCD_ShowString(0, 0, (uint8_t*)"Wave:Square");   break;
            case 1: LCD_ShowString(0, 0, (uint8_t*)"Wave:Sawtooth"); break;
            case 2: LCD_ShowString(0, 0, (uint8_t*)"Wave:Sine");     break;
          }
          LCD_ShowString(0, 1, (uint8_t*)"F:    Hz D:  %");
          LCD_ShowNum(2, 1, wave_freq, 4);
          LCD_ShowNum(11, 1, duty_point*100/128, 2);
          break;
          
        case 2: // PB10 (频率增加)
          if(wave_freq < 2000)
          {
            wave_freq += FREQ_STEP;
            Wave_UpdateFreq();
            LCD_ShowNum(2, 1, wave_freq, 4);
          }
          break;
          
        case 3: // PB11 (频率减少)
          if(wave_freq > 500)
          {
            wave_freq -= FREQ_STEP;
            Wave_UpdateFreq();
            LCD_ShowNum(2, 1, wave_freq, 4);
          }
          break;
          
        case 4: // PB13 (占空比增加)
          if(duty_point < 102) 
          {
            duty_point += DUTY_STEP;
            LCD_ShowNum(11, 1, duty_point*100/128, 2);
          }
          break;
          
        case 5: // PB14 (占空比减少)
          if(duty_point > 26) 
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
// 高频定时器中断：发送波形点阵 (128点/周期)
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  uint8_t dac_val = 0;
  
  if(htim->Instance == TIM2)
  {
    wave_index++;
    if(wave_index >= 128) wave_index = 0;
    
    switch(wave_type)
    {
      case 0: // 方波 (8位，最大255)
        dac_val = (wave_index < duty_point) ? 255 : 0;
        break;
      case 1: // 锯齿波 (8位，平滑上升)
        dac_val = (wave_index * 255) / 127;
        break;
      case 2: // 正弦波 (查表)
        dac_val = sin_table[wave_index];
        break;
      default:
        dac_val = 0;
        break;
    }
    
    // 【性能核心点】：直接操作底层寄存器，保留高8位，低8位直接装载波形数据
    // 并行打入 PA0~PA7，极大降低了单片机的负荷，且输出完美同步
    GPIOA->ODR = (GPIOA->ODR & 0xFF00) | dac_val; 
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
#endif