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
#include "note_conversion.h"
#include "logic_events.h"/*the event types now live in this header*/
#include "logic_task.h"/*the LogicTask prototype*/
#include "ui_task.h"/*gives main.c the UiTask function, the uiTaskId declaration and the flag names*/
#include <stdbool.h>
#include <stdint.h>


#define LED_GREEN_PIN   GPIO_PIN_12
#define LED_YELLOW_PIN  GPIO_PIN_13
#define LED_RED_PIN     GPIO_PIN_14
#define LED_BLUE_PIN    GPIO_PIN_15
#define LED_PORT        GPIOD
#define STABLE_FRAMES_REQUIRED 3U/*a note must last 3 frames, 3 x 64 ms = 192 ms, so short notes are caught*/
#define LEVEL_DIP_DB  3.0f/*a 6 dB drop is half the amplitude; raise if one long note posts twice, lower if a repeated note posts once*/
#define LOGIC_QUEUE_DEPTH 8U/*how many messages the queue holds*/
#define LOCK_NOTE_MIN 60U/*notes below this number are treated as noise; noise was 41 to 54 and your whistle 86 to 96*/

static uint8_t candidateNote      = 0U;
static uint8_t candidateFrames    = 0U;
static bool    noteAlreadyPosted  = false;
static float levelPeakDbfs   = 0.0f;
static float levelValleyDbfs = 0.0f;
static bool  waitingForRise  = false;


static float s_frame[PD_FFT_LEN];

static const osThreadAttr_t pdmTaskAttributes = {
    .name     = "PdmTask",
    .priority = osPriorityHigh//stack_size left 0 = use the Default Thread Stack size from RTX_Config.h
};


osThreadId_t pdmTaskId;//no static: audio_in.c also uses it; must be valid before the DMA starts
osThreadId_t fftTaskId;/*no static: audio_in.c also uses it*/
osMessageQueueId_t logicEventQueue;/*ID (identifier) of the event queue; no static so other files can use it later*/
osMutexId_t lockStateMutex;/*ID (identifier) of the lock; no static so lock_state.c can use it later*/

static const osMutexAttr_t lockStateMutexAttributes = {/*settings for the mutex*/
    .name      = "LockStateMutex",/*name shown in the RTX RTOS debug window*/
    .attr_bits = osMutexPrioInherit/*a low-priority task holding the lock is boosted while a higher-priority task waits*/
};

/* Globals for Keil Watch window */
PitchResult g_pitch;
uint32_t    g_framesProcessed;
uint32_t    g_framesDropped;

typedef struct {/*debug only: what the board hears right now, updated every 64 ms*/
    float   hz;/*measured frequency in Hz; the floor is 262 Hz*/
    uint8_t number;/*note number; the floor is 60*/
    char    name[4];/*musical name, such as C4, or -- when the sound is too quiet or unclear*/
    uint8_t kept;/*1 = at or above the floor (note 60), 0 = below the floor and thrown away*/
} NoteDebug_t;/*name of the debug type*/
NoteDebug_t g_noteNow;/*debug only: add this one name to the Watch window and expand it*/

static void SystemClock_Config(void);
static void LED_Init(void);
static void Button_Init(void);/*prototype: sets up the B1 button interrupt*/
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

/* Call once per FFT frame. "detected" means the SNR and level gates passed. */
static void StableNoteGate(bool detected, uint8_t noteNumber, float levelDbfs)
{
    if (!detected) {                          /* silence or noise: re-arm the gate */
        candidateFrames   = 0U;
        noteAlreadyPosted = false;
				waitingForRise = false;
        return;
    }
		if (noteAlreadyPosted) {
    if (!waitingForRise) {
        if (levelDbfs > levelPeakDbfs) { levelPeakDbfs = levelDbfs; }
        if ((levelPeakDbfs - levelDbfs) >= LEVEL_DIP_DB) {
            waitingForRise  = true;
            levelValleyDbfs = levelDbfs;
        }
    } else {
        if (levelDbfs < levelValleyDbfs) { levelValleyDbfs = levelDbfs; }
        if ((levelDbfs - levelValleyDbfs) >= LEVEL_DIP_DB) {
            waitingForRise    = false;
            candidateFrames   = 0U;
            noteAlreadyPosted = false;
						        }
    }
}
    if ((noteNumber == candidateNote) && (candidateFrames > 0U)) {
        if (candidateFrames < UINT8_MAX) { candidateFrames++; }
    } else {                                  /* new note: start counting again */
        candidateNote     = noteNumber;
        candidateFrames   = 1U;
        noteAlreadyPosted = false;
				waitingForRise = false;
				levelPeakDbfs  = levelDbfs;
    }

    if ((candidateFrames >= STABLE_FRAMES_REQUIRED) && !noteAlreadyPosted) {
        LogicEvent_t event = { LogicEventNote, noteNumber, levelDbfs, osKernelGetTickCount() };
        (void)osMessageQueuePut(logicEventQueue, &event, 0U, 0U);   /* never block FftTask */
        noteAlreadyPosted = true;
				waitingForRise = false;
				levelPeakDbfs  = levelDbfs;
    }
}

static void FftTask(void *argument)
{
    uint32_t wc;
    uint32_t lastWc = 0U;
    (void)argument;

    for (;;) {
        uint32_t flags = osThreadFlagsWait(FLAG_HOP_READY, osFlagsWaitAny, osWaitForever);
        if ((flags & 0x80000000U) != 0U) {
            continue;
        }
        wc = AudioIn_GetWriteCount();
        if (wc < PD_FFT_LEN) {                     /* window not full yet */
            continue;
        }
        if ((lastWc != 0U) && ((wc - lastWc) >= (2U * PD_HOP))) {
            g_framesDropped++;                     /* a whole hop was skipped */
        }
        lastWc = wc;

        AudioIn_CopyLatest(s_frame, PD_FFT_LEN, wc);
        Pitch_Process(s_frame, &g_pitch);//function that finds the pitch in one frame
        g_framesProcessed++;
				        uint8_t noteNumber = NoteConversion_FromFrequency(g_pitch.peakHz);/*convert the measured frequency to a note number*/
        StableNoteGate((g_pitch.snrDb >= PD_MIN_SNR_DB) && (g_pitch.levelDbfs >= PD_MIN_LEVEL_DBFS) && (noteNumber >= LOCK_NOTE_MIN), noteNumber, g_pitch.levelDbfs);/*a note only counts if it is loud enough, clean enough and not below LOCK_NOTE_MIN*/
        //the "detected value": g_pitch.snrDb >= PD_MIN_SNR_DB) && (g_pitch.levelDbfs >= PD_MIN_LEVEL_DBFS)
				        g_noteNow.hz = g_pitch.peakHz;/*copy the measured frequency*/
        g_noteNow.number = noteNumber;/*copy the note number*/
        g_noteNow.kept = (noteNumber >= LOCK_NOTE_MIN) ? 1U : 0U;/*1 when at or above the floor, 0 when below*/
        if ((g_pitch.snrDb >= PD_MIN_SNR_DB) && (g_pitch.levelDbfs >= PD_MIN_LEVEL_DBFS)) {/*loud and clear enough to be a real pitch*/
            NoteConversion_ToName(noteNumber, g_noteNow.name);/*write its musical name*/
        } else {/*too quiet or unclear: not a real note*/
            g_noteNow.name[0] = '-';/*first dash*/
            g_noteNow.name[1] = '-';/*second dash*/
            g_noteNow.name[2] = '\0';/*end of the text*/
        }
    }
}

static const osThreadAttr_t fftTaskAttributes = {
    .name     = "FftTask",
    .priority = osPriorityAboveNormal
};

osThreadId_t logicTaskId;/*ID (identifier) of LogicTask*/
static const osThreadAttr_t logicTaskAttributes = {/*settings for LogicTask*/
    .name     = "LogicTask",/*name shown in the RTX RTOS debug window*/
    .priority = osPriorityNormal/*normal priority; Step 8 explains the choice*/
};

static const osThreadAttr_t uiTaskAttributes = {/*the settings for UiTask, copied from logicTaskAttributes*/
    .name = "UiTask",/*the name shown in the debugger*/
    .priority = osPriorityNormal/*same priority as LogicTask*/
};

osTimerId_t noteGapTimer;/*ID (identifier) of the timer that resets a half-finished tune; no static so LogicTask can restart it later*/
osTimerId_t relockTimer;/*ID of the timer that locks again after an unlock*/
osTimerId_t learnBlinkTimer;/*ID of the timer that blinks the LED while learning*/

static void NoteGapTimerCallback(void *argument)
{
    /*NoteGapTimerCallback*/
    /*Posts a timeout message to the queue when the note-gap timer runs out*/
    (void)argument;/*the argument is not used; this stops a compiler warning*/
    LogicEvent_t event = { LogicEventTimeout, 0U, 0.0f, 0U };/*build a timeout message; the other fields are not used*/
    (void)osMessageQueuePut(logicEventQueue, &event, 0U, 0U);/*put the message in the queue; timeout 0 means never wait*/
}

static void RelockTimerCallback(void *argument)
{
    /*RelockTimerCallback*/
    /*Posts a relock message to the queue when the relock timer runs out*/
    (void)argument;/*the argument is not used; this stops a compiler warning*/
    LogicEvent_t event = { LogicEventRelock, 0U, 0.0f, 0U };/*build a relock message; the other fields are not used*/
    (void)osMessageQueuePut(logicEventQueue, &event, 0U, 0U);/*put the message in the queue; timeout 0 means never wait*/
}

static void LearnBlinkTimerCallback(void *argument)
{
    /*LearnBlinkTimerCallback*/
    /*Tells UiTask to flip the blink on every tick; it only sets a flag and never waits*/
    (void)argument;/*the argument is not used; this stops a compiler warning*/
    (void)osThreadFlagsSet(uiTaskId, FLAG_BLINK_TICK);/*wake UiTask with the blink flag*/
}

int main(void)
{

    HAL_Init();//also starts the TIM6 tick thru HAL_InitTick()
    SystemClock_Config();
    LED_Init();
		Button_Init();/*set up the B1 button interrupt*/

    if (Pitch_Init() != 0)   Error_Handler();
    if (AudioIn_Init() != 0) Error_Handler();
		//AudioIn_Start() is gone from here: PdmTask starts the DMA
		
		(void)osKernelInitialize();//must come before any osThreadNew() call; prepares the kernel b4 any objects are created
		logicEventQueue = osMessageQueueNew(LOGIC_QUEUE_DEPTH, sizeof(LogicEvent_t), NULL);/*create the queue; NULL means default settings*/
if (logicEventQueue == NULL) Error_Handler();/*stop and light the red LED if the queue was not created*/

lockStateMutex = osMutexNew(&lockStateMutexAttributes);/*create the mutex with the settings above*/
if (lockStateMutex == NULL) Error_Handler();/*stop and light the red LED if the mutex was not created*/
		noteGapTimer    = osTimerNew(NoteGapTimerCallback,    osTimerOnce,     NULL, NULL);/*one-shot timer: runs once, then stops*/
	if (noteGapTimer == NULL) Error_Handler();/*stop and light the red LED if the note-gap timer was not created*/
		relockTimer     = osTimerNew(RelockTimerCallback,     osTimerOnce,     NULL, NULL);/*one-shot timer*/
	if (relockTimer == NULL) Error_Handler();/*stop and light the red LED if the relock timer was not created*/
		learnBlinkTimer = osTimerNew(LearnBlinkTimerCallback, osTimerPeriodic, NULL, NULL);/*periodic timer: repeats until stopped*/
	if (learnBlinkTimer == NULL) Error_Handler();/*stop and light the red LED if the blink timer was not created*/
    pdmTaskId = osThreadNew(PdmTask, NULL, &pdmTaskAttributes);
    if (pdmTaskId == NULL) Error_Handler();
    fftTaskId = osThreadNew(FftTask, NULL, &fftTaskAttributes);
    if (fftTaskId == NULL) Error_Handler();
    logicTaskId = osThreadNew(LogicTask, NULL, &logicTaskAttributes);/*create LogicTask*/
    if (logicTaskId == NULL) Error_Handler();/*stop and light the red LED if the task was not created*/
		    uiTaskId = osThreadNew(UiTask, NULL, &uiTaskAttributes);/*create UiTask; uiTaskId is defined in ui_task.c*/
    if (uiTaskId == NULL) { Error_Handler(); }/*creation failed, so stop in the error handler*/
    (void)osKernelStart();//starts the scheduler and never returns
		for (;;) { }//only reached if the kernel fails to start
		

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

static void Button_Init(void)
{
    /*Button_Init*/
    /*Sets up pin PA0 (button B1) to cause an interrupt when the button is pressed*/
    GPIO_InitTypeDef gpio = {0};/*settings structure, all zero to start*/

    __HAL_RCC_GPIOA_CLK_ENABLE();/*turn on the clock for GPIO (General Purpose Input/Output) port A*/
    gpio.Pin  = GPIO_PIN_0;/*PA0 is the user button B1*/
    gpio.Mode = GPIO_MODE_IT_RISING;/*interrupt on the rising edge, which is the moment of pressing*/
    gpio.Pull = GPIO_NOPULL;/*no internal pull resistor, because the board's button circuit already holds PA0 low*/
    HAL_GPIO_Init(GPIOA, &gpio);/*apply the settings*/
    HAL_NVIC_SetPriority(EXTI0_IRQn, 5U, 0U);/*set how urgent the interrupt is; a lower number is more urgent*/
    HAL_NVIC_EnableIRQ(EXTI0_IRQn);/*turn the interrupt on in the NVIC (Nested Vectored Interrupt Controller)*/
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