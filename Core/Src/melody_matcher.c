/*melody_matcher.c*/

#include "melody_matcher.h"/*the MatchResult_t type and the function prototype*/

MatchResult_t MelodyMatcher_Step(const uint8_t *storedNotes, uint8_t storedLength,/*the stored melody and its length*/
                                 uint8_t *progressIndex, uint8_t *previousNote,/*where this attempt is so far*/
                                 uint8_t newNote, uint8_t toleranceSemitones)/*the heard note and how far off it may be*/
{
    /*MelodyMatcher_Step*/
    /*Compares the step from the previous note to the new note against the stored step*/
    if ((storedLength == 0U) || (*progressIndex >= storedLength)) {/*nothing stored, or progress is out of range*/
        *progressIndex = 0U;/*start the attempt over*/
        return MatchResultRejected;/*report a rejected note*/
    }

    if (*progressIndex == 0U) {/*first note of the attempt: it only sets the reference*/
        *previousNote  = newNote;/*remember this note for the next comparison*/
        *progressIndex = 1U;/*one note accepted so far*/
        return (storedLength == 1U) ? MatchResultComplete : MatchResultAccepted;/*a one-note melody is complete already*/
    }

    int32_t heardStep  = (int32_t)newNote - (int32_t)*previousNote;/*semitones between the last heard note and this one*/
    int32_t storedStep = (int32_t)storedNotes[*progressIndex] - (int32_t)storedNotes[*progressIndex - 1U];/*semitones between the same two stored notes*/
    int32_t difference = heardStep - storedStep;/*how far the heard step is from the stored step*/
    if (difference < 0) { difference = -difference; }/*make the difference positive*/

        if (difference > (int32_t)toleranceSemitones) {/*the step is too far off*/
        *previousNote  = newNote;/*use this wrong note as the first note of a new attempt*/
        *progressIndex = 1U;/*the new attempt already has one note*/
        return MatchResultRejected;/*report a rejected note*/
    }

    *previousNote = newNote;/*this note becomes the reference for the next one*/
    (*progressIndex)++;/*one more note accepted*/
    if (*progressIndex >= storedLength) {/*that was the last note of the melody*/
        *progressIndex = 0U;/*reset for the next attempt*/
        return MatchResultComplete;/*report a complete melody*/
    }
    return MatchResultAccepted;/*note accepted, melody not finished yet*/
}