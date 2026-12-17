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

volatile uint8_t g_noteLog[16];/*debug only: the last 16 note numbers LogicTask handed to the lock*/
volatile uint8_t g_resultLog[16];/*debug only: the result for each of those notes, as the number of the LockNoteResult_t entry counting from 0 in lock_state.h*/
volatile uint32_t g_noteLogCount;/*debug only: how many notes have been handled in total*/
volatile uint8_t g_dbgMode;/*debug only: 0 locked, 1 learning, 2 unlocked*/
volatile uint8_t g_dbgMelodyLength;/*debug only: how many notes are stored*/
volatile uint8_t g_dbgProgress;/*debug only: how many notes of this attempt have been accepted*/
volatile uint8_t g_dbgMelody[MELODY_MAX_NOTES];/*debug only: a copy of the stored melody notes*/
volatile uint32_t g_buildMarker = 0U;/*debug only: becomes 7 on a B1 press, which proves the new build is on the board*/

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
    if ((lockState.mode == LockModeLearning) && (lockState.melodyLength > 0U) && ((noteNumber + 1U) >= lockState.melodyNotes[lockState.melodyLength - 1U]) && (noteNumber <= (lockState.melodyNotes[lockState.melodyLength - 1U] + 1U))) {/*learning and within 1 of the last stored note, so it is the same note wobbling*/
        noteNumber = 0U;/*mark it as a repeat so it is not stored*/
    }
    if ((lockState.mode == LockModeLocked) && (lockState.progressIndex > 0U) && ((noteNumber + 1U) >= lockState.previousNote) && (noteNumber <= (lockState.previousNote + 1U))) {/*locked and within 1 of the last heard note, so it is the same note wobbling*/
        noteNumber = 0U;/*mark it as a repeat so it is not compared*/
    }
    if ((noteNumber != 0U) && (lockState.mode == LockModeLocked) && (lockState.melodyLength > 0U)) {/*a new note while locked: compare it*/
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
    } else if ((noteNumber != 0U) && (lockState.mode == LockModeLearning)) {/*a new note while learning: store it*/
        if (lockState.melodyLength < MELODY_MAX_NOTES) {/*only if there is room*/
            lockState.melodyNotes[lockState.melodyLength] = noteNumber;/*save the note*/
            lockState.melodyLength++;/*one more note stored*/
            result = LockNoteAccepted;/*report a stored note*/
        }
    }
    g_noteLog[g_noteLogCount % 16U] = noteNumber;/*debug: save the note number in the next log slot, wrapping after 16*/
    g_resultLog[g_noteLogCount % 16U] = (uint8_t)result;/*debug: save the result in the same slot*/
    g_noteLogCount++;/*debug: count this note*/
    g_dbgMode = (uint8_t)lockState.mode;/*debug: copy the current mode*/
    g_dbgMelodyLength = lockState.melodyLength;/*debug: copy the stored melody length*/
    g_dbgProgress = lockState.progressIndex;/*debug: copy the attempt progress*/
    for (uint8_t i = 0U; i < MELODY_MAX_NOTES; i++) {/*debug: copy each stored note*/
        g_dbgMelody[i] = lockState.melodyNotes[i];/*debug: copy one stored note*/
    }/*end of the debug copy loop*/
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
	    g_buildMarker = 7U;/*debug only: set on every B1 press, so the linker keeps the marker*/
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