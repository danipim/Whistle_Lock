/*melody_matcher.h*/

#ifndef MELODY_MATCHER_H/*start of the include guard, so the file is only read once*/
#define MELODY_MATCHER_H/*marks this header as already read*/

#include <stdint.h>/*gives the uint8_t and int32_t types*/

typedef enum { MatchResultAccepted, MatchResultComplete, MatchResultRejected } MatchResult_t;/*the three possible answers of one matching step*/

MatchResult_t MelodyMatcher_Step(const uint8_t *storedNotes, uint8_t storedLength,/*prototype: the stored melody and its length*/
                                 uint8_t *progressIndex, uint8_t *previousNote,/*where the attempt is so far*/
                                 uint8_t newNote, uint8_t toleranceSemitones);/*the heard note and how far off it may be*/

#endif/*end of the include guard*/