/**
 * audio_in.h - MP45DT02 PDM microphone capture on STM32F4-DISC1
 *
 * I2S2 (SPI2) master-receive clocks the mic at 1.024 MHz (PB10 = CLK,
 * PC3 = DOUT). DMA1 Stream3 / Channel 0 streams the raw PDM bits into a
 * circular ping-pong buffer. Each half (1 ms of audio) is decimated by
 * 64 with ST's PDM2PCM library into 16 PCM samples @ 16 kHz, which are
 * appended to a ring buffer that the main loop reads from.
 */
#ifndef AUDIO_IN_H
#define AUDIO_IN_H
#define FLAG_HOP_READY    0x01U   /* a full 64 ms hop of new samples is ready */
#define SAMPLES_PER_HOP   1024U   /* 64 ms at 16 kHz */


#include "cmsis_os2.h" //defines osThreadId_t and osThreadFlagsSet
#define FLAG_HALF_FIRST    0x01U //first half of pdmDmaBuf is ready
#define FLAG_HALF_SECOND   0x02U //second half of pdmDmaBuf is ready

#include <stdint.h>
#include "stm32f4xx_hal.h"

#define AUDIO_FS_HZ       16000U   /* PCM output sample rate              */
#define AUDIO_RING_LEN    4096U    /* PCM ring length, must be power of 2 */

extern I2S_HandleTypeDef hi2s2;
extern DMA_HandleTypeDef hdma_spi2_rx;

int      AudioIn_Init(void);       /* CRC + PDM filter + I2S2 + DMA; 0 = OK */
int      AudioIn_Start(void);      /* start circular DMA;           0 = OK */
void     AudioIn_Stop(void);

/* Total PCM samples written since start (wraps at 2^32, use unsigned math) */
uint32_t AudioIn_GetWriteCount(void);

/* Copy n samples ending at absolute sample index endCount into dst,
 * scaled to float in [-1, 1). n must be <= AUDIO_RING_LEN. */
void     AudioIn_CopyLatest(float *dst, uint32_t n, uint32_t endCount);
void AudioIn_ProcessReady(uint32_t flags);//process whichever DMA half or halves the flags name

extern volatile uint32_t g_audioErrors;

#endif /* AUDIO_IN_H */
