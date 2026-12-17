/*lock_state.c*/
/*Hold the lock's saved data (stored melody, mode and progress) 
* and the only functions allowed to read or change it, so the 
* tasks that share it can never change it at the same time.*/

#include "lock_state.h"/*the types from the header above*/
#include "cmsis_os2.h"/*gives the osMutexId_t type*/
#include "melody_matcher.h"

extern osMutexId_t lockStateMutex;/*the mutex ID; main.c creates it, 
									so this file only borrows it*/

static LockState_t lockState;/*the one shared copy of the lock data; 
								static so only this file can touch it*/
								
void LockState_Snapshot(LockState_t *copy)
{
    /*LockState_Snapshot*/
    /*Copies the lock data into the caller's own copy while holding the mutex, so the caller reads a consistent copy*/
    (void)osMutexAcquire(lockStateMutex, osWaitForever);/*take the lock; wait as long as needed*/
    *copy = lockState;/*copy the shared data into the caller's copy*/
    (void)osMutexRelease(lockStateMutex);/*give the lock back right away*/
}
LockNoteResult_t LockState_HandleNote(uint8_t noteNumber, uint8_t toleranceSemitones)
{
    /*LockState_HandleNote*/
    /*Compares or learns one heard note while holding the mutex, and reports what happened*/
    LockNoteResult_t result = LockNoteIgnored;/*assume the note changes nothing*/

    (void)osMutexAcquire(lockStateMutex, osWaitForever);/*take the lock*/
    if ((lockState.mode == LockModeLocked) && (lockState.melodyLength > 0U)) {/*locked and a melody is stored: compare the note*/
        MatchResult_t match = MelodyMatcher_Step(lockState.melodyNotes, lockState.melodyLength,/*the stored melody*/
                                                 &lockState.progressIndex, &lockState.previousNote,/*this attempt so far*/
                                                 noteNumber, toleranceSemitones);/*the heard note and the allowed difference*/
        if (match == MatchResultRejected) {/*the note did not fit*/
            result = LockNoteRejected;/*report a wrong note*/
        } else if (match == MatchResultComplete) {/*that was the last note*/
            lockState.mode = LockModeUnlocked;/*unlock*/
            result = LockNoteUnlocked;/*report the unlock*/
        } else {/*the note fit and the melody is not finished*/
            result = LockNoteAccepted;/*report an accepted note*/
        }
    } else if (lockState.mode == LockModeLearning) {/*learning: store the note*/
        if (lockState.melodyLength < MELODY_MAX_NOTES) {/*only if there is room*/
            lockState.melodyNotes[lockState.melodyLength] = noteNumber;/*save the note*/
            lockState.melodyLength++;/*one more note stored*/
            result = LockNoteAccepted;/*report a stored note*/
        }
    }
    (void)osMutexRelease(lockStateMutex);/*give the lock back*/
    return result;/*tell the caller what happened*/
}

void LockState_HandleTimeout(void)
{
    /*LockState_HandleTimeout*/
    /*Starts the attempt over when the note-gap timer runs out*/
    (void)osMutexAcquire(lockStateMutex, osWaitForever);/*take the lock*/
    if (lockState.mode == LockModeLocked) {/*only a locked attempt can time out*/
        lockState.progressIndex = 0U;/*start the attempt over*/
    }
    (void)osMutexRelease(lockStateMutex);/*give the lock back*/
}

void LockState_HandleRelock(void)
{
    /*LockState_HandleRelock*/
    /*Locks again when the relock timer runs out*/
    (void)osMutexAcquire(lockStateMutex, osWaitForever);/*take the lock*/
    if (lockState.mode == LockModeUnlocked) {/*only an unlocked lock can relock*/
        lockState.mode = LockModeLocked;/*lock again*/
        lockState.progressIndex = 0U;/*start with a fresh attempt*/
    }
    (void)osMutexRelease(lockStateMutex);/*give the lock back*/
}

void LockState_HandleButton(void)
{
    /*LockState_HandleButton*/
    /*Switches between locked and learning when button B1 is pressed, while holding the mutex*/
    (void)osMutexAcquire(lockStateMutex, osWaitForever);/*take the lock*/
    if (lockState.mode == LockModeLocked) {/*locked: start learning a new melody*/
        lockState.mode = LockModeLearning;/*switch to learning mode*/
        lockState.melodyLength = 0U;/*clear the old melody so a new one can be stored*/
        lockState.progressIndex = 0U;/*clear any half-finished attempt*/
    } else if (lockState.mode == LockModeLearning) {/*learning: finish learning*/
        if (lockState.melodyLength < 2U) {/*fewer than two notes were learned, so there is no step to compare*/
            lockState.melodyLength = 0U;/*discard the melody*/
        }
        lockState.mode = LockModeLocked;/*switch back to locked mode*/
        lockState.progressIndex = 0U;/*start with a fresh attempt*/
    }/*in unlocked mode the button does nothing*/
    (void)osMutexRelease(lockStateMutex);/*give the lock back*/
}