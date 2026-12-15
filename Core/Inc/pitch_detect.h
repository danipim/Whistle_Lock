/**
 * pitch_detect.h - FFT-based 440 Hz detector with smoothing/hysteresis
 */
#ifndef PITCH_DETECT_H
#define PITCH_DETECT_H

#include <stdint.h>
#include "audio_in.h"

/* ---- Analysis ---------------------------------------------------- */
#define PD_FS_HZ            ((float)AUDIO_FS_HZ)
#define PD_FFT_LEN          2048U      /* 7.81 Hz bins, 128 ms window        */
#define PD_HOP              1024U      /* 50 % overlap -> new result / 64 ms */

/* ---- Detection (tune these) -------------------------------------- */
#define PD_TARGET_HZ        440.0f
#define PD_TOL_HZ           8.0f       /* +/- ~31 cents (semitone = 25 Hz)   */
#define PD_SEARCH_MIN_HZ    60.0f      /* dominant-peak search band          */
#define PD_SEARCH_MAX_HZ    2200.0f
#define PD_MIN_SNR_DB       15.0f      /* peak vs. mean of rest of band      */
#define PD_MIN_LEVEL_DBFS   -55.0f     /* ignore near-silence                */
#define PD_PEAK_EXCL_BINS   4U         /* bins either side excluded from floor */

/* ---- Smoothing ----------------------------------------------------- */
#define PD_CONF_ALPHA       0.35f      /* EMA of per-frame hit (0/1)         */
#define PD_LED_ON_THRESH    0.60f      /* ~3 consecutive hits to turn on     */
#define PD_LED_OFF_THRESH   0.30f      /* ~3 consecutive misses to turn off  */
#define PD_FREQ_ALPHA       0.25f      /* EMA of measured frequency (display)*/

typedef struct {
    float   peakHz;        /* interpolated dominant frequency this frame */
    float   smoothedHz;    /* EMA of peakHz over frames that hit         */
    float   snrDb;
    float   levelDbfs;
    float   confidence;    /* smoothed 0..1                              */
    uint8_t hit;           /* this frame matched 440 Hz                  */
    uint8_t ledOn;         /* debounced output                           */
} PitchResult;

int  Pitch_Init(void);                                     /* 0 = OK */
void Pitch_Process(const float *frame, PitchResult *out);  /* PD_FFT_LEN samples */

#endif /* PITCH_DETECT_H */
