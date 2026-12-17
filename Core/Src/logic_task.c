/*logic_task.c*/

#include "logic_events.h"/*the LogicEvent_t type and the queue ID*/
#include "lock_state.h"/*the lock data and its functions*/
#include "logic_task.h"/*this file's own prototype*/
#include "ui_task.h"/*gives LogicTask uiTaskId and FLAG_STATE_CHANGED so it can tell UiTask to redraw*/

#define TOLERANCE_SEMITONES 2U/*a held note can read one number high or low, so a step can be off by 2*/
#define NOTE_GAP_MS 5000U/*how long to wait between notes before a half-finished attempt starts over*/
#define RELOCK_MS 10000U/*how long the lock stays unlocked before it locks again*/

void LogicTask(void *argument)
{
    /*LogicTask*/
    /*Waits for events from the queue and updates the lock data for each one*/
    LogicEvent_t event;/*room to hold the event taken from the queue*/
    (void)argument;/*the argument is not used; this stops a compiler warning*/

    for (;;) {/*run forever*/
        if (osMessageQueueGet(logicEventQueue, &event, NULL, osWaitForever) != osOK) {/*wait here until an event arrives*/
            continue;/*if the wait failed, wait again*/
        }

        switch (event.type) {/*act on the kind of event*/
        case LogicEventNote: {/*FftTask heard a stable note*/
            LockNoteResult_t result = LockState_HandleNote(event.noteNumber, TOLERANCE_SEMITONES);/*compare or learn the note under the mutex*/
                        if (result == LockNoteAccepted) {/*the note fit the melody or was stored*/
                (void)osTimerStart(noteGapTimer, (NOTE_GAP_MS * osKernelGetTickFreq()) / 1000U);/*restart the note-gap timer, converting milliseconds to ticks*/
            } else if (result == LockNoteUnlocked) {/*that was the last note of the melody*/
                (void)osTimerStop(noteGapTimer);/*the attempt is finished, so the note-gap timer is not needed*/
                (void)osTimerStart(relockTimer, (RELOCK_MS * osKernelGetTickFreq()) / 1000U);/*start the relock timer, converting milliseconds to ticks*/
                (void)osThreadFlagsSet(uiTaskId, FLAG_STATE_CHANGED);/*wake UiTask so the green LED turns on*/
            }/*ignored and rejected notes need no timer action*/
            break;/*done with this event*/
        }
        case LogicEventTimeout:/*the note-gap timer ran out*/
            LockState_HandleTimeout();/*start the attempt over*/
            break;/*done with this event*/
        case LogicEventRelock:/*the relock timer ran out*/
            LockState_HandleRelock();/*lock again*/
				            (void)osThreadFlagsSet(uiTaskId, FLAG_STATE_CHANGED);/*wake UiTask so the red LED turns on*/
            break;/*done with this event*/
        default:/*any other value*/
            break;/*ignore it*/
        }
    }
}