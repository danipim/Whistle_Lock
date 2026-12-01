/**
 * pitch_detect.c - 440 Hz detection with CMSIS-DSP real FFT
 *
 * Per frame (2048 samples, every 1024 new samples):
 *   1. remove DC, measure RMS level
 *   2. Hann window
 *   3. arm_rfft_fast_f32 -> |X[k]|^2
 *   4. find the dominant peak in 60..2000 Hz
 *   5. parabolic interpolation on log-magnitude for sub-bin frequency
 *   6. hit = peak within 440 +/- tol AND SNR above threshold AND level above floor
 *   7. smoothing: EMA of hit -> confidence, LED with on/off hysteresis
 *
 * Requiring 440 Hz to be the *dominant* peak rejects e.g. a 220 Hz tone
 * whose 2nd harmonic lands on 440 Hz.
 */
#include <math.h>
#include "arm_math.h"
#include "pitch_detect.h"

#define LED_GREEN_PIN   GPIO_PIN_12
#define LED_YELLOW_PIN  GPIO_PIN_13
#define LED_RED_PIN     GPIO_PIN_14
#define LED_BLUE_PIN    GPIO_PIN_15
#define LED_PORT        GPIOD

#define BIN_HZ      (PD_FS_HZ / (float)PD_FFT_LEN)
#define HALF_LEN    (PD_FFT_LEN / 2U)
#define EPS         1e-20f

static arm_rfft_fast_instance_f32 s_rfft;
static float32_t s_window[PD_FFT_LEN];
static float32_t s_work[PD_FFT_LEN];
static float32_t s_spec[PD_FFT_LEN];   /* packed: [DC, Nyq, re1, im1, ...] */
static float32_t s_mag2[HALF_LEN];

static float32_t s_conf;
static float32_t s_freqAvg;
static uint8_t   s_led;

static uint32_t s_kMin;
static uint32_t s_kMax;

int Pitch_Init(void)
{
    uint32_t i;

    if (arm_rfft_fast_init_f32(&s_rfft, PD_FFT_LEN) != ARM_MATH_SUCCESS) {
        return -1;
    }

    for (i = 0; i < PD_FFT_LEN; i++) {
        s_window[i] = 0.5f - 0.5f * cosf(2.0f * PI * (float)i / (float)(PD_FFT_LEN - 1U));
    }

    s_kMin = (uint32_t)(PD_SEARCH_MIN_HZ / BIN_HZ);
    s_kMax = (uint32_t)(PD_SEARCH_MAX_HZ / BIN_HZ);
    if (s_kMin < 1U)            s_kMin = 1U;              /* need k-1 */
    if (s_kMax > HALF_LEN - 2U) s_kMax = HALF_LEN - 2U;   /* need k+1 */

    s_conf    = 0.0f;
    s_freqAvg = 0.0f;
    s_led     = 0U;
    return 0;
}

void Pitch_Process(const float *frame, PitchResult *out)
{
    float32_t mean, rms, peak, noise, sum;
    float32_t a, b, c, denom, delta, freq, snrDb, levelDb;
    uint32_t  idx, k, j, cnt;
    uint8_t   hit;

    /* 1. DC removal + level */
    arm_mean_f32((float32_t *)frame, PD_FFT_LEN, &mean);
    arm_offset_f32((float32_t *)frame, -mean, s_work, PD_FFT_LEN);
    arm_rms_f32(s_work, PD_FFT_LEN, &rms);
    levelDb = 20.0f * log10f(rms + 1e-12f);

    /* 2. window, 3. FFT (rfft_fast modifies its input buffer) */
    arm_mult_f32(s_work, s_window, s_work, PD_FFT_LEN);
    arm_rfft_fast_f32(&s_rfft, s_work, s_spec, 0);
    s_spec[0] = 0.0f;   /* DC   */
    s_spec[1] = 0.0f;   /* Nyquist (packed into the imag slot of bin 0) */
    arm_cmplx_mag_squared_f32(s_spec, s_mag2, HALF_LEN);

    /* 4. dominant peak in search band */
    arm_max_f32(&s_mag2[s_kMin], s_kMax - s_kMin + 1U, &peak, &idx);
    k = s_kMin + idx;

    /* noise floor: mean power of the band excluding the peak region */
    sum = 0.0f;
    cnt = 0U;
    for (j = s_kMin; j <= s_kMax; j++) {
        if ((j + PD_PEAK_EXCL_BINS < k) || (j > k + PD_PEAK_EXCL_BINS)) {
            sum += s_mag2[j];
            cnt++;
        }
    }
    noise = (cnt > 0U) ? (sum / (float32_t)cnt) : EPS;
    snrDb = 10.0f * log10f((peak + EPS) / (noise + EPS));

    /* 5. parabolic interpolation on log power */
    a = logf(s_mag2[k - 1U] + EPS);
    b = logf(s_mag2[k]      + EPS);
    c = logf(s_mag2[k + 1U] + EPS);
    denom = a - 2.0f * b + c;
    delta = (fabsf(denom) > 1e-12f) ? (0.5f * (a - c) / denom) : 0.0f;
    if (delta >  0.5f) delta =  0.5f;
    if (delta < -0.5f) delta = -0.5f;
    freq = ((float32_t)k + delta) * BIN_HZ;

    /* 6. per-frame decision */
    hit = (fabsf(freq - PD_TARGET_HZ) <= PD_TOL_HZ) &&
          (snrDb   >= PD_MIN_SNR_DB) &&
          (levelDb >= PD_MIN_LEVEL_DBFS);

    /* 7. smoothing + hysteresis */
    s_conf += PD_CONF_ALPHA * ((hit ? 1.0f : 0.0f) - s_conf);
    if (!s_led && (s_conf >= PD_LED_ON_THRESH)) {
        s_led = 1U;
    } else if (s_led && (s_conf <= PD_LED_OFF_THRESH)) {
        s_led = 0U;
    }

    if (hit) {
				HAL_GPIO_WritePin(LED_PORT, LED_YELLOW_PIN, GPIO_PIN_SET);
        s_freqAvg = (s_freqAvg == 0.0f) ? freq
                                        : s_freqAvg + PD_FREQ_ALPHA * (freq - s_freqAvg);
    }

    out->peakHz     = freq;
    out->smoothedHz = s_freqAvg;
    out->snrDb      = snrDb;
    out->levelDbfs  = levelDb;
    out->confidence = s_conf;
    out->hit        = hit;
    out->ledOn      = s_led;
}
