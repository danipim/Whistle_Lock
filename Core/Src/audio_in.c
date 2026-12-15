/**
 * audio_in.c - PDM capture (I2S2 + DMA) and PDM->PCM conversion
 *
 * Clocking:
 *   PLLI2S: 1 MHz (HSE 8 MHz / PLLM 8) * N 213 / R 2 = 106.5 MHz I2SCLK
 *   I2S2 AudioFreq = 32 kHz, 16-bit data, 32-bit frame -> BCLK = 1.024 MHz
 *   PDM 1.024 MHz / decimation 64 = 16 kHz PCM
 *
 * Per 1 ms: 1024 PDM bits = 64 half-words in -> 16 PCM samples out.
 * DMA buffer holds 2 ms (128 half-words); half/complete callbacks each
 * process 1 ms.
 *
 * NOTE: DMA cannot reach CCM RAM (0x10000000) on the F407. Keep these
 * buffers in normal SRAM (the default for Keil IRAM1 at 0x20000000).
 */
#include "audio_in.h"
#include "pdm2pcm_glo.h"     /* ST PDM2PCM library (STM32_Audio/Addons/PDM) */


#define PDM_DECIMATION          64U
#define PCM_PER_MS              (AUDIO_FS_HZ / 1000U)                   /* 16  */
#define PDM_HALFWORDS_PER_MS    ((PCM_PER_MS * PDM_DECIMATION) / 16U)   /* 64  */
#define DMA_BUF_LEN             (2U * PDM_HALFWORDS_PER_MS)             /* 128 */
#define RING_MASK               (AUDIO_RING_LEN - 1U)

#define LED_GREEN_PIN   GPIO_PIN_12
#define LED_YELLOW_PIN  GPIO_PIN_13
#define LED_RED_PIN     GPIO_PIN_14
#define LED_BLUE_PIN    GPIO_PIN_15
#define LED_PORT        GPIOD

#if (AUDIO_RING_LEN & RING_MASK) != 0
#error "AUDIO_RING_LEN must be a power of two"
#endif

I2S_HandleTypeDef hi2s2;
DMA_HandleTypeDef hdma_spi2_rx;

uint16_t pdmDmaBuf[DMA_BUF_LEN];//reinsert: static
static uint16_t pdmSwapped[PDM_HALFWORDS_PER_MS];
int16_t  pcmChunk[PCM_PER_MS];//reinsert: static

static PDM_Filter_Handler_t pdmHandle;
static PDM_Filter_Config_t  pdmConfig;

static int16_t           ring[AUDIO_RING_LEN];
static volatile uint32_t writeCount;

volatile uint32_t g_audioErrors;
extern osThreadId_t fftTaskId;   /* defined in main.c */
static uint32_t samplesSinceLastHop;

/* Called at the end of process_pdm_half(): each 1 ms half-buffer adds 16 PCM samples. */
static void CountSamplesAndFlagFft(uint32_t newSamples)
{
    samplesSinceLastHop += newSamples;
    if (samplesSinceLastHop >= SAMPLES_PER_HOP) {
        samplesSinceLastHop -= SAMPLES_PER_HOP;
        (void)osThreadFlagsSet(fftTaskId, FLAG_HOP_READY);
    }
}



/* ------------------------------------------------------------------ */
/* PDM2PCM filter                                                      */
/* ------------------------------------------------------------------ */
static int pdm_filter_init(void)
{
    /* The ST PDM library checks the CRC peripheral (MCU lock). If the CRC
     * clock is off, PDM_Filter() silently outputs zeros. */
    __HAL_RCC_CRC_CLK_ENABLE();
    CRC->CR = CRC_CR_RESET;

    /* Same settings as ST's stm32f4_discovery_audio.c BSP: I2S delivers
     * 16-bit words MSB-first, we byte-swap them, then feed the library as
     * a little-endian, LSB-first byte stream. */
    pdmHandle.bit_order        = PDM_FILTER_BIT_ORDER_LSB;
    pdmHandle.endianness       = PDM_FILTER_ENDIANNESS_LE;
    pdmHandle.high_pass_tap    = 2122358088;   /* ~0.988 in Q31, DC blocker */
    pdmHandle.in_ptr_channels  = 1;
    pdmHandle.out_ptr_channels = 1;
    if (PDM_Filter_Init(&pdmHandle) != 0U) {
        return -1;
    }

    pdmConfig.decimation_factor     = PDM_FILTER_DEC_FACTOR_64;
    pdmConfig.output_samples_number = PCM_PER_MS;
    // ECM orig: pdmConfig.mic_gain              = 24;        /* dB, range -12..51 */
    pdmConfig.mic_gain              = 30;    /* dB, range -12..51 */
    if (PDM_Filter_setConfig(&pdmHandle, &pdmConfig) != 0U) {
        return -2;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* I2S2 + DMA                                                          */
/* ------------------------------------------------------------------ */
static int i2s2_init(void)
{
    hi2s2.Instance            = SPI2;
    hi2s2.Init.Mode           = I2S_MODE_MASTER_RX;
    hi2s2.Init.Standard       = I2S_STANDARD_LSB;
    hi2s2.Init.DataFormat     = I2S_DATAFORMAT_16B;
    hi2s2.Init.MCLKOutput     = I2S_MCLKOUTPUT_DISABLE;
    hi2s2.Init.AudioFreq      = 2U * AUDIO_FS_HZ;   /* 32 kHz -> 1.024 MHz BCLK */
    hi2s2.Init.CPOL           = I2S_CPOL_HIGH;
    hi2s2.Init.ClockSource    = I2S_CLOCK_PLL;
    hi2s2.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_DISABLE;
    return (HAL_I2S_Init(&hi2s2) == HAL_OK) ? 0 : -1;  /* calls HAL_I2S_MspInit */
}

/* Called by HAL_I2S_Init(). If CubeMX generated this in
 * stm32f4xx_hal_msp.c, delete one of the two copies. */
void HAL_I2S_MspInit(I2S_HandleTypeDef *hi2s)
{
    GPIO_InitTypeDef gpio = {0};

    if (hi2s->Instance != SPI2) {
        return;
    }

    __HAL_RCC_SPI2_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();

    /* PB10 -> I2S2_CK (mic CLK) */
    gpio.Pin       = GPIO_PIN_10;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* PC3 -> I2S2_SD (mic DOUT) */
    gpio.Pin       = GPIO_PIN_3;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* SPI2_RX: DMA1 Stream3, Channel 0, circular, half-word <-> half-word */
    hdma_spi2_rx.Instance                 = DMA1_Stream3;
    hdma_spi2_rx.Init.Channel             = DMA_CHANNEL_0;
    hdma_spi2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_spi2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_spi2_rx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_spi2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_spi2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_spi2_rx.Init.Mode                = DMA_CIRCULAR;
    hdma_spi2_rx.Init.Priority            = DMA_PRIORITY_HIGH;
    hdma_spi2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_spi2_rx) != HAL_OK) {
        g_audioErrors++;
    }
    __HAL_LINKDMA(hi2s, hdmarx, hdma_spi2_rx);

    HAL_NVIC_SetPriority(DMA1_Stream3_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream3_IRQn);
}

void HAL_I2S_MspDeInit(I2S_HandleTypeDef *hi2s)
{
    if (hi2s->Instance != SPI2) {
        return;
    }
    __HAL_RCC_SPI2_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_10);
    HAL_GPIO_DeInit(GPIOC, GPIO_PIN_3);
    HAL_DMA_DeInit(hi2s->hdmarx);
    HAL_NVIC_DisableIRQ(DMA1_Stream3_IRQn);
}

/* If CubeMX also generates this in stm32f4xx_it.c, keep only one. */
void DMA1_Stream3_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_spi2_rx);
}


/* ------------------------------------------------------------------ */
/* DMA callbacks: 1 ms of PDM -> 16 PCM samples -> ring buffer         */
/* ------------------------------------------------------------------ */
static void process_pdm_half(const uint16_t *src)
{
    uint32_t i;
    uint32_t w;
		// ECM
//		HAL_GPIO_WritePin(LED_PORT, LED_YELLOW_PIN, GPIO_PIN_SET);
	
    /* I2S shifts the bitstream in MSB-first per 16-bit word; swap bytes so
     * the library sees the bytes in arrival order (HTONS in the ST BSP). */
    for (i = 0; i < PDM_HALFWORDS_PER_MS; i++) {
        pdmSwapped[i] = (uint16_t)__REV16(src[i]);
    }

    (void)PDM_Filter((uint8_t *)pdmSwapped, pcmChunk, &pdmHandle);

    w = writeCount;
    for (i = 0; i < PCM_PER_MS; i++) {
        ring[(w + i) & RING_MASK] = pcmChunk[i];
    }
    writeCount = w + PCM_PER_MS;   /* publish after data is in place */
		CountSamplesAndFlagFft(PCM_PER_MS);

}
extern osThreadId_t pdmTaskId;//extern = defined in another file (main.c)


void HAL_I2S_RxHalfCpltCallback(I2S_HandleTypeDef *hi2s)
{
    if (hi2s->Instance == SPI2) {
        (void)osThreadFlagsSet(pdmTaskId, FLAG_HALF_FIRST);//ISR-safe
    }
}

void HAL_I2S_RxCpltCallback(I2S_HandleTypeDef *hi2s)
{
    if (hi2s->Instance == SPI2) {
        (void)osThreadFlagsSet(pdmTaskId, FLAG_HALF_SECOND);
    }
}

/* PdmTask calls this with the flags it received. It lives here because
 * pdmDmaBuf and PDM_HALFWORDS_PER_MS are only visible inside audio_in.c. */
void AudioIn_ProcessReady(uint32_t flags)
{
    if ((flags & FLAG_HALF_FIRST) != 0U)  { process_pdm_half(&pdmDmaBuf[0]); }
    if ((flags & FLAG_HALF_SECOND) != 0U) { process_pdm_half(&pdmDmaBuf[PDM_HALFWORDS_PER_MS]); }
}


void HAL_I2S_ErrorCallback(I2S_HandleTypeDef *hi2s)
{
    if (hi2s->Instance == SPI2) {
        g_audioErrors++;
    }
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
int AudioIn_Init(void)
{
    writeCount    = 0;
    g_audioErrors = 0;
    if (pdm_filter_init() != 0) {
        return -1;
    }
    if (i2s2_init() != 0) {
        return -2;
    }
    return 0;
}

int AudioIn_Start(void)
{
    /* Size is in 16-bit data items for a 16-bit I2S format */
    return (HAL_I2S_Receive_DMA(&hi2s2, pdmDmaBuf, DMA_BUF_LEN) == HAL_OK) ? 0 : -1;
}

void AudioIn_Stop(void)
{
    (void)HAL_I2S_DMAStop(&hi2s2);
}

uint32_t AudioIn_GetWriteCount(void)
{
    return writeCount;
}

void AudioIn_CopyLatest(float *dst, uint32_t n, uint32_t endCount)
{
    const float scale = 1.0f / 32768.0f;
    uint32_t start = endCount - n;
    uint32_t i;

    for (i = 0; i < n; i++) {
        dst[i] = (float)ring[(start + i) & RING_MASK] * scale;
    }
}
