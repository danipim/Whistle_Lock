/*logic_task.c*/

#include "logic_events.h"/*the LogicEvent_t type and the queue ID*/
#include "lock_state.h"/*the lock data and its functions*/
#include "logic_task.h"/*this file's own prototype*/

#define TOLERANCE_SEMITONES 1U/*how many semitones a heard step may differ from the stored step; 1 is a starting choice, Step 9 sets it from your data*/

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
            (void)result;/*not used yet; the timers step and the UiTask step use it*/
            break;/*done with this event*/
        }
        case LogicEventTimeout:/*the note-gap timer ran out*/
            LockState_HandleTimeout();/*start the attempt over*/
            break;/*done with this event*/
        case LogicEventRelock:/*the relock timer ran out*/
            LockState_HandleRelock();/*lock again*/
            break;/*done with this event*/
        default:/*any other value*/
            break;/*ignore it*/
        }
    }
}