/*ui_task.h*/

#ifndef UI_TASK_H/*start of the include guard, so the file is only read once*/
#define UI_TASK_H/*marks this header as already read*/

#include "cmsis_os2.h"/*gives osThreadId_t*/

#define FLAG_BUTTON_PRESS   0x01U/*flag: button B1 was pressed*/
#define FLAG_STATE_CHANGED  0x02U/*flag: LogicTask changed the lock data*/
#define FLAG_BLINK_TICK     0x04U/*flag: the blink timer ticked*/

extern osThreadId_t uiTaskId;/*UiTask's ID; defined in ui_task.c, used by main.c and the timer callback*/
void UiTask(void *argument);/*the task function; defined in ui_task.c in the next item, created in main.c*/

#endif/*end of the include guard*/