/*logic_events.h*/

#ifndef LOGIC_EVENTS_H/*start of the include guard, so the file is only read once*/
#define LOGIC_EVENTS_H/*marks this header as already read*/

#include <stdint.h>/*gives the uint8_t and uint32_t types*/
#include "cmsis_os2.h"/*gives osMessageQueueId_t*/

typedef enum {/*start of the list of event kinds*/
    LogicEventNote,/*FftTask heard a stable note*/
    LogicEventTimeout,/*the note-gap timer ran out*/
    LogicEventRelock/*the auto-relock timer ran out*/
} LogicEventType_t;/*name of the list type*/

typedef struct {/*start of one message*/
    LogicEventType_t type;/*which kind of event this is*/
    uint8_t          noteNumber;/*the note, used only for LogicEventNote*/
    float            levelDbfs;/*loudness in dBFS (decibels relative to full scale)*/
    uint32_t         tickCount;/*kernel time when the event happened*/
} LogicEvent_t;/*name of the message type*/

extern osMessageQueueId_t logicEventQueue;/*the queue ID; main.c creates it*/
extern osTimerId_t noteGapTimer;/*main.c creates it; LogicTask restarts it after each accepted note*/
extern osTimerId_t relockTimer;/*main.c creates it; LogicTask starts it after an unlock*/
extern osTimerId_t learnBlinkTimer;/*main.c creates it; UiTask starts and stops it around learning mode*/

#endif/*end of the include guard*/