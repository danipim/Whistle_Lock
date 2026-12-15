#include <math.h>
#include <stdint.h>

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
