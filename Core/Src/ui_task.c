/*ui_task.c*/

#include "ui_task.h"/*the flags and the task ID declaration*/
#include "stm32f4xx_hal.h"/*gives GPIO_PIN_0 and the HAL button callback*/
#include "lock_state.h"/*gives ui_task.c the LockState_HandleButton prototype*/
#define DEBOUNCE_MS 20U/*how many milliseconds to wait for the button to stop bouncing*/

osThreadId_t uiTaskId;/*UiTask's ID; no static, because main.c fills it in when it creates the task*/

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    /*HAL_GPIO_EXTI_Callback*/
    /*Runs inside the interrupt when a button pin fires; it only sets a flag for UiTask and does nothing else*/
    if (GPIO_Pin == GPIO_PIN_0) {/*the B1 button was pressed*/
        (void)osThreadFlagsSet(uiTaskId, FLAG_BUTTON_PRESS);/*wake UiTask with the button flag; flag only, nothing else*/
    }
}

static void DrawLeds(void)
{
    /*DrawLeds*/
    /*Lights the LED that matches the lock mode, using a snapshot so the mutex is held only briefly*/
    LockState_t snapshot;/*our own copy of the lock data*/
    LockState_Snapshot(&snapshot);/*copy the shared lock data under the mutex*/
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_14, (snapshot.mode == LockModeLocked) ? GPIO_PIN_SET : GPIO_PIN_RESET);/*red LED on only when locked*/
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_15, (snapshot.mode == LockModeLearning) ? GPIO_PIN_SET : GPIO_PIN_RESET);/*blue LED on only when learning*/
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_12, (snapshot.mode == LockModeUnlocked) ? GPIO_PIN_SET : GPIO_PIN_RESET);/*green LED on only when unlocked*/
}

void UiTask(void *argument)
{
    /*UiTask*/
    /*Sleeps until the button, LogicTask or the blink timer sets a flag, then reacts to it*/
    (void)argument;/*the argument is not used; this stops a compiler warning*/

    for (;;) {/*run forever*/
        uint32_t flags = osThreadFlagsWait(FLAG_BUTTON_PRESS | FLAG_STATE_CHANGED | FLAG_BLINK_TICK,/*sleep until any of the three flags is set*/
                                           osFlagsWaitAny, osWaitForever);/*any one flag wakes the task; wait as long as needed*/
        if ((flags & 0x80000000U) != 0U) { continue; }/*an error code came back instead of flags, so wait again*/

        if ((flags & FLAG_BUTTON_PRESS) != 0U) {/*the button interrupt set the button flag*/
            (void)osDelay((DEBOUNCE_MS * osKernelGetTickFreq()) / 1000U);/*wait out the bounce, converting milliseconds to ticks*/
            (void)osThreadFlagsClear(FLAG_BUTTON_PRESS);/*throw away bounce edges that set the flag again meanwhile*/
            if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_SET) {/*check the button is still held down, so it was a real press*/
                LockState_HandleButton();/*switch between locked and learning under the mutex*/
            }
        }

        DrawLeds();/*redraw the LEDs after every wake-up so they always match the lock mode*/
    }
}