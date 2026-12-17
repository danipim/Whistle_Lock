/*note_conversion.c*/
#include <math.h>/*gives log2f*/
#include <stdint.h>/*gives uint8_t*/
#include "note_conversion.h"/*this file's own prototypes, so the compiler checks they match*/

/* Note number 69 is A at 440 Hz; each +1 is one semitone. */
uint8_t NoteConversion_FromFrequency(float frequencyHz)
{
    float noteNumber = 69.0f + 12.0f * log2f(frequencyHz / 440.0f);//the standard MIDI (Musical Instrument Digital Interface) note-number formula
	/*
		 Note numbers turn frequencies into equal steps of one semitone 
	  (the smallest step on a piano, one twelfth of an octave), which 
	  is what makes a melody recognizable in any starting key.
	*/
    if (noteNumber < 0.0f)   { noteNumber = 0.0f; }
    if (noteNumber > 127.0f) { noteNumber = 127.0f; }
    return (uint8_t)(noteNumber + 0.5f);//round to the nearest whole semitone
}

static const char noteLetters[12][3] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};/*the 12 note names; # means the in-between key just above*/

void NoteConversion_ToName(uint8_t noteNumber, char *nameOut)
{
    /*NoteConversion_ToName*/
    /*Turns a note number into its musical name, for example 60 into C4, for the Watch window*/
    uint8_t index = noteNumber % 12U;/*which of the 12 names: the names repeat every 12 keys*/
    uint8_t octave = (uint8_t)((noteNumber / 12U) - 1U);/*which repeat it is: note 60 gives 4*/
    uint8_t position = 0U;/*next free character in nameOut*/
    nameOut[position++] = noteLetters[index][0];/*the letter, such as C*/
    if (noteLetters[index][1] != '\0') {/*this name has a second character*/
        nameOut[position++] = noteLetters[index][1];/*add the # sign*/
    }
    nameOut[position++] = (char)('0' + octave);/*the octave digit, such as 4*/
    nameOut[position] = '\0';/*end of the text*/
}