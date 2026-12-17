#ifndef NOTE_CONVERSION_H
#define NOTE_CONVERSION_H

#include <stdint.h>

uint8_t NoteConversion_FromFrequency(float frequencyHz);
void NoteConversion_ToName(uint8_t noteNumber, char *nameOut);/*writes the musical name of a note number, such as C4, into nameOut (needs room for 4 characters)*/

#endif