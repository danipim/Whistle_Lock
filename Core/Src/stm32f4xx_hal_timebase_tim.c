//file: stm32f4xx_hal_timebase_tim.c
//Goal: this script mirrors what CubeMX generates for a TIM6 timebase.
/*
TIM6
   -'basic' timer
	 -can count
	 -can raise an interrupt
	 -has no pin outputs
	 -has no PWM
	 -has no input-capture channels
*/


#include "stm32f4xx_hal.h"

TIM_HandleTypeDef htim6;

/* The HAL calls this at start-up and again after every clock change. */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    RCC_ClkInitTypeDef clockConfig;
    uint32_t           flashLatency;
    uint32_t           timerClockHz;
    uint32_t           prescalerValue;

    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, TickPriority, 0U);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    __HAL_RCC_TIM6_CLK_ENABLE();

    HAL_RCC_GetClockConfig(&clockConfig, &flashLatency);
    if (clockConfig.APB1CLKDivider == RCC_HCLK_DIV1) {
        timerClockHz = HAL_RCC_GetPCLK1Freq();
    } else {
        timerClockHz = 2U * HAL_RCC_GetPCLK1Freq();      /* timers run at twice the bus clock */
    }

    prescalerValue = (timerClockHz / 1000000U) - 1U;     /* timer counts at 1 MHz */

    htim6.Instance               = TIM6;
    htim6.Init.Prescaler         = prescalerValue;
    htim6.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim6.Init.Period            = (1000000U / 1000U) - 1U;   /* 1000 counts at 1 MHz = 1 ms */
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    if (HAL_TIM_Base_Init(&htim6) == HAL_OK) {
        return HAL_TIM_Base_Start_IT(&htim6);
    }
    return HAL_ERROR;
}

void HAL_SuspendTick(void) { __HAL_TIM_DISABLE_IT(&htim6, TIM_IT_UPDATE); }
void HAL_ResumeTick(void)  { __HAL_TIM_ENABLE_IT(&htim6, TIM_IT_UPDATE); }

void TIM6_DAC_IRQHandler(void) { HAL_TIM_IRQHandler(&htim6); }

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        HAL_IncTick();                                   /* the HAL's 1 ms counter (uwTick) */
    }
}