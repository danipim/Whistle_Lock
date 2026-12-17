/*lock_state.h*/

#ifndef LOCK_STATE_H/*start of the include guard, so the file is only read once*/
#define LOCK_STATE_H/*marks this header as already read*/

#include <stdint.h>/*gives the uint8_t type*/

#define MELODY_MAX_NOTES 8U/*longest melody supported; 8 is a starting choice, write it in the playbook blank*/

typedef enum { LockModeLocked, LockModeLearning, LockModeUnlocked } LockMode_t;/*the three modes the lock can be in*/

typedef struct {/*start of the lock data*/
    uint8_t    melodyNotes[MELODY_MAX_NOTES];/*stored note numbers*/
    uint8_t    melodyLength;/*how many notes are stored*/
    LockMode_t mode;/*current mode*/
    uint8_t    progressIndex;/*notes accepted in this attempt*/
    uint8_t    previousNote;/*last accepted note in this attempt*/
} LockState_t;/*name of the lock data type*/

typedef enum { LockNoteIgnored, LockNoteAccepted, LockNoteUnlocked, LockNoteRejected } LockNoteResult_t;/*what happened to one heard note*/

LockNoteResult_t LockState_HandleNote(uint8_t noteNumber, uint8_t toleranceSemitones);/*compare or learn one note*/
void LockState_HandleTimeout(void);/*start the attempt over after a note gap*/
void LockState_HandleRelock(void);/*lock again after the relock time*/
void LockState_HandleButton(void);/*switch between locked and learning when button B1 is pressed*/
void LockState_Snapshot(LockState_t *copy);/*copies the lock data into the caller's own copy while holding the mutex*/
#endif/*end of the include guard*/