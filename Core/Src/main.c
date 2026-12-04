/**
 * main.c - STM32F4-DISC1 (STM32F407VG) 440 Hz pitch detector
 *
 * CLAUDE CODE
 *
 * Green LED (PD12) lights while a 440 Hz tone is detected on the
 * on-board MP45DT02 MEMS microphone. Red LED (PD14) = init error.
 *
 * Clocks: HSE 8 MHz -> SYSCLK 168 MHz, AHB 168, APB1 42, APB2 84.
 *         PLLI2S 106.5 MHz for I2S2 (see audio_in.c).
 */
#include "stm32f4xx_hal.h"
#include "audio_in.h"
#include "pitch_detect.h"


#define LED_GREEN_PIN   GPIO_PIN_12
#define LED_YELLOW_PIN  GPIO_PIN_13
#define LED_RED_PIN     GPIO_PIN_14
#define LED_BLUE_PIN    GPIO_PIN_15
#define LED_PORT        GPIOD


static float s_frame[PD_FFT_LEN];

static const osThreadAttr_t pdmTaskAttributes = {
    .name     = "PdmTask",
    .priority = osPriorityHigh//stack_size left 0 = use the Default Thread Stack size from RTX_Config.h
};


osThreadId_t pdmTaskId;//no static: audio_in.c also uses it; must be valid before the DMA starts

/* Globals for Keil Watch window */
PitchResult g_pitch;
uint32_t    g_framesProcessed;
uint32_t    g_framesDropped;

static void SystemClock_Config(void);
static void LED_Init(void);
void Error_Handler(void);

static void PdmTask(void *argument)
{
    (void)argument;
    if (AudioIn_Start() != 0) {//start DMA only after the kernel is running
        Error_Handler();
    }

    for (;;) {
        uint32_t flags = osThreadFlagsWait(FLAG_HALF_FIRST | FLAG_HALF_SECOND,
                                           osFlagsWaitAny, osWaitForever);
        if ((flags & 0x80000000U) != 0U) {//error code returned instead of flags
            continue;
        }
        if (flags == (FLAG_HALF_FIRST | FLAG_HALF_SECOND)) {
            g_audioErrors++;//both halves pending: one 1 ms deadline was missed
        }
        AudioIn_ProcessReady(flags);//converts whichever half (or both) is ready
    }
}

int main(void)
{
    uint32_t nextEnd;
    uint32_t wc;

    HAL_Init();//also starts the TIM6 tick thru HAL_InitTick()
    SystemClock_Config();
    LED_Init();

    if (Pitch_Init() != 0)   Error_Handler();
    if (AudioIn_Init() != 0) Error_Handler();
		//AudioIn_Start() is gone from here: PdmTask starts the DMA
		
		(void)osKernelInitialize();//must come before any osThreadNew() call; prepares the kernel b4 any objects are created
    pdmTaskId = osThreadNew(PdmTask, NULL, &pdmTaskAttributes);
    if (pdmTaskId == NULL) Error_Handler();
    (void)osKernelStart();//starts the scheduler and never returns
	
    nextEnd = PD_FFT_LEN;   /* first frame once the window is full */
//ECM
		 HAL_GPIO_WritePin(LED_PORT, LED_BLUE_PIN, GPIO_PIN_SET);
		 

	
    for (;;) {
        wc = AudioIn_GetWriteCount();

        if ((int32_t)(wc - nextEnd) < 0) {
            __WFI();        /* woken every 1 ms by DMA / SysTick */
            continue;
        }

        /* Fell so far behind that the frame start was overwritten: resync */
        if ((wc - nextEnd) > (AUDIO_RING_LEN - PD_FFT_LEN)) {
            nextEnd = wc;
            g_framesDropped++;
        }

        AudioIn_CopyLatest(s_frame, PD_FFT_LEN, nextEnd);
        nextEnd += PD_HOP;

        Pitch_Process(s_frame, &g_pitch);
        g_framesProcessed++;

        HAL_GPIO_WritePin(LED_PORT, LED_GREEN_PIN,
                          g_pitch.ledOn ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

/* ------------------------------------------------------------------ */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef       osc  = {0};
    RCC_ClkInitTypeDef       clk  = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    /* HSE 8 MHz -> PLL: /8 *336 /2 = 168 MHz, /7 = 48 MHz (USB) */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM       = 8;
    osc.PLL.PLLN       = 336;
    osc.PLL.PLLP       = RCC_PLLP_DIV2;
 // ECM - CubeMX value:
 // osc.PLL.PLLQ       = 4;   
    osc.PLL.PLLQ       = 7;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) Error_Handler();
  
    /** Initializes the CPU, AHB and APB buses clocks */
    clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                         RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4;
    clk.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK) Error_Handler();

    /* PLLI2S: 1 MHz * 213 / 2 = 106.5 MHz -> I2S2 32 kHz (1.024 MHz BCLK) */
    pclk.PeriphClockSelection = RCC_PERIPHCLK_I2S;
    pclk.PLLI2S.PLLI2SN       = 213;
    pclk.PLLI2S.PLLI2SR       = 2;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) Error_Handler();
}

static void LED_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    HAL_GPIO_WritePin(LED_PORT, LED_GREEN_PIN | LED_RED_PIN, GPIO_PIN_RESET);

    gpio.Pin   = LED_GREEN_PIN | LED_RED_PIN | LED_BLUE_PIN | LED_YELLOW_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_PORT, &gpio);
}

void Error_Handler(void)
{
    __disable_irq();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    HAL_GPIO_WritePin(LED_PORT, LED_RED_PIN, GPIO_PIN_SET);
    for (;;) { }
}

/* If CubeMX generated stm32f4xx_it.c, it already has this: keep only one. */
/*
void SysTick_Handler(void)
{
    HAL_IncTick();
}
*/
/* SysTick_Handler is provided by RTX5; HAL tick moves to TIM6*/