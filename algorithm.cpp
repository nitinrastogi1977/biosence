// ============================================================
//  algorithm.cpp — Maxim Integrated SpO2 / Heart-Rate Algorithm
//  Ported from Maxim AN6428 open-source reference implementation.
//  SpO2 polynomial: −45.060·R² + 30.354·R + 94.845
// ============================================================

#include "algorithm.h"
#include "config.h"
#include <string.h>

// ── Forward declarations ─────────────────────────────────────
static void sort_temp_swap(int32_t *a, int32_t *b);

// ============================================================
//  Public: main algorithm entry point
// ============================================================
void maxim_heart_rate_and_oxygen_saturation(
    uint32_t *ir_buffer,   int32_t n_ir_buf_len,
    uint32_t *red_buffer,
    int32_t  *pn_spo2,     int8_t  *pch_spo2_valid,
    int32_t  *pn_hr,       int8_t  *pch_hr_valid)
{
    static int32_t an_x[BUFFER_SIZE];          // DC-removed & inverted IR
    static int32_t an_y[BUFFER_SIZE];          // DC-removed Red (for ratio)
    int32_t  n_peak_locs[15];
    int32_t  n_npks;
    int32_t  n_spo2_calc;
    int32_t  i, k;

    // ── Defaults ─────────────────────────────────────────────
    *pch_hr_valid   = 0;
    *pch_spo2_valid = 0;
    *pn_hr          = -1;
    *pn_spo2        = -1;

    // ── 1. DC mean of IR ─────────────────────────────────────
    int64_t ir_sum = 0;
    for (k = 0; k < n_ir_buf_len; k++) ir_sum += ir_buffer[k];
    int32_t ir_mean = (int32_t)(ir_sum / n_ir_buf_len);

    // Finger-on check: IR mean must be reasonable
    // MAX30102 ambient with no finger ≈ < 50000 counts
    if (ir_mean < 50000L) {
        return;   // No finger detected
    }

    // ── 2. Invert & remove DC from IR ────────────────────────
    //   Inversion: heartbeat peaks become local maxima (easier to find)
    for (k = 0; k < n_ir_buf_len; k++) {
        an_x[k] = ir_mean - (int32_t)ir_buffer[k];
    }

    // ── 3. 4-point moving average on IR ──────────────────────
    for (k = 0; k <= n_ir_buf_len - MA4_SIZE; k++) {
        an_x[k] = (an_x[k] + an_x[k+1] + an_x[k+2] + an_x[k+3]) / MA4_SIZE;
    }
    // Zero out the tail that the filter doesn't cover
    for (k = n_ir_buf_len - MA4_SIZE + 1; k < n_ir_buf_len; k++) an_x[k] = 0;

    // ── 4. Find peaks in DC-removed, filtered IR ─────────────
    //   min_height  : peaks must exceed 0.5% of full scale (rough SNR check)
    //   min_distance: PEAK_MIN_DISTANCE samples (prevents double-counting)
    //   max_num     : 15 peaks
    int32_t n_th1 = 0;
    for (k = 0; k < n_ir_buf_len - MA4_SIZE; k++) {
        if (an_x[k] > n_th1) n_th1 = an_x[k];
    }
    n_th1 = n_th1 / 4;   // 25 % of max amplitude as minimum height threshold

    maxim_find_peaks(n_peak_locs, &n_npks,
                     an_x, n_ir_buf_len - MA4_SIZE,
                     n_th1, PEAK_MIN_DISTANCE, 15);

    // ── 5. Heart rate from inter-peak intervals ───────────────
    if (n_npks >= 2) {
        int32_t n_peak_interval_sum = 0;
        for (i = 1; i < n_npks; i++) {
            n_peak_interval_sum += (n_peak_locs[i] - n_peak_locs[i-1]);
        }
        int32_t n_peak_interval_avg = n_peak_interval_sum / (n_npks - 1);

        if (n_peak_interval_avg > 0) {
            // HR [bpm] = (samples/sec × 60) / samples_per_beat
            *pn_hr = (int32_t)((float)SAMPLE_RATE_HZ * 60.0f / (float)n_peak_interval_avg);
            if (*pn_hr >= MIN_HR_BPM && *pn_hr <= MAX_HR_BPM) {
                *pch_hr_valid = 1;
            } else {
                *pn_hr = -1;  // Out of physiological range → discard
            }
        }
    }

    // ── 6. SpO2: AC/DC ratio of Red vs IR ────────────────────
    //   For each inter-peak segment, compute RMS of AC component
    //   and DC mean for both channels, then average the ratio R.
    if (n_npks >= 2 && *pch_hr_valid) {
        // DC mean for Red
        int64_t red_sum = 0;
        for (k = 0; k < n_ir_buf_len; k++) red_sum += red_buffer[k];
        int32_t red_mean = (int32_t)(red_sum / n_ir_buf_len);

        // Build DC-removed Red array (same polarity as raw — not inverted)
        for (k = 0; k < n_ir_buf_len; k++) {
            an_y[k] = (int32_t)red_buffer[k] - red_mean;
        }
        // 4-point MA on Red
        for (k = 0; k <= n_ir_buf_len - MA4_SIZE; k++) {
            an_y[k] = (an_y[k] + an_y[k+1] + an_y[k+2] + an_y[k+3]) / MA4_SIZE;
        }

        // Accumulate ratio over each inter-peak window
        int32_t n_ratio_count = 0;
        float   f_ratio_sum   = 0.0f;

        for (i = 0; i < n_npks - 1; i++) {
            int32_t seg_start = n_peak_locs[i];
            int32_t seg_end   = n_peak_locs[i+1];
            int32_t seg_len   = seg_end - seg_start;
            if (seg_len < 2) continue;

            // RMS of AC components over the segment
            int64_t ir_ac_sq_sum  = 0;
            int64_t red_ac_sq_sum = 0;
            for (k = seg_start; k < seg_end; k++) {
                ir_ac_sq_sum  += (int64_t)an_x[k] * an_x[k];
                red_ac_sq_sum += (int64_t)an_y[k] * an_y[k];
            }
            float ir_ac_rms  = sqrtf((float)ir_ac_sq_sum  / seg_len);
            float red_ac_rms = sqrtf((float)red_ac_sq_sum / seg_len);

            // DC for this segment
            int64_t ir_dc_seg  = 0, red_dc_seg = 0;
            for (k = seg_start; k < seg_end; k++) {
                ir_dc_seg  += ir_buffer[k];
                red_dc_seg += red_buffer[k];
            }
            float ir_dc  = (float)ir_dc_seg  / seg_len;
            float red_dc = (float)red_dc_seg / seg_len;

            if (ir_dc > 0.0f && red_dc > 0.0f && ir_ac_rms > 0.0f) {
                float R = (red_ac_rms / red_dc) / (ir_ac_rms / ir_dc);
                f_ratio_sum += R;
                n_ratio_count++;
            }
        }

        if (n_ratio_count > 0) {
            float R_avg = f_ratio_sum / (float)n_ratio_count;

            // Maxim polynomial: SpO2 = −45.060·R² + 30.354·R + 94.845
            n_spo2_calc = (int32_t)(-45.060f * R_avg * R_avg
                                    + 30.354f * R_avg
                                    + 94.845f + 0.5f);   // +0.5 for rounding

            if (n_spo2_calc >= 70 && n_spo2_calc <= 100) {
                *pn_spo2        = n_spo2_calc;
                *pch_spo2_valid = 1;
            }
        }
    }
}

// ============================================================
//  Peak-finding helpers
// ============================================================

// Sort ascending in-place (insertion sort, small arrays only)
void maxim_sort_ascend(int32_t *vals, int32_t size) {
    for (int i = 1; i < size; i++) {
        int32_t key = vals[i];
        int j = i - 1;
        while (j >= 0 && vals[j] > key) { vals[j+1] = vals[j]; j--; }
        vals[j+1] = key;
    }
}

static void sort_temp_swap(int32_t *a, int32_t *b) {
    int32_t t = *a; *a = *b; *b = t;
}

// Sort indices by descending value of x[index]
void maxim_sort_indices_descend(int32_t *x, int32_t *indices, int32_t size) {
    // Insertion sort on indices
    for (int i = 1; i < size; i++) {
        int32_t key_idx = indices[i];
        int j = i - 1;
        while (j >= 0 && x[indices[j]] < x[key_idx]) {
            indices[j+1] = indices[j]; j--;
        }
        indices[j+1] = key_idx;
    }
}

// Pass 1: find all local maxima above min_height
void maxim_peaks_above_min_height(
    int32_t *locs,  int32_t *n_peaks,
    int32_t *x,     int32_t size,
    int32_t min_height)
{
    *n_peaks = 0;
    for (int i = 1; i < size - 1; i++) {
        if (x[i] > min_height && x[i] > x[i-1] && x[i] >= x[i+1]) {
            locs[(*n_peaks)++] = i;
            i++;  // skip next — already less than x[i]
        }
    }
}

// Pass 2: remove peaks that are closer than min_distance
//   Keep the taller peak of each close pair.
void maxim_remove_close_peaks(
    int32_t *locs,  int32_t *n_peaks,
    int32_t *x,     int32_t min_distance)
{
    // Sort by descending amplitude, remove smaller neighbour
    int32_t indices[15];
    for (int i = 0; i < *n_peaks; i++) indices[i] = i;
    maxim_sort_indices_descend(x, indices, *n_peaks);   // indices now highest-first

    int32_t removed[15] = {0};
    for (int i = 0; i < *n_peaks; i++) {
        if (removed[indices[i]]) continue;
        for (int j = i + 1; j < *n_peaks; j++) {
            if (removed[indices[j]]) continue;
            if (abs(locs[indices[i]] - locs[indices[j]]) < min_distance)
                removed[indices[j]] = 1;
        }
    }

    // Compact
    int32_t n_new = 0;
    for (int i = 0; i < *n_peaks; i++) {
        if (!removed[i]) locs[n_new++] = locs[i];
    }
    *n_peaks = n_new;
    maxim_sort_ascend(locs, *n_peaks);   // restore time order
}

// Combined: find up to max_num peaks
void maxim_find_peaks(
    int32_t *locs,        int32_t *n_peaks,
    int32_t *x,           int32_t size,
    int32_t min_height,   int32_t min_distance, int32_t max_num)
{
    maxim_peaks_above_min_height(locs, n_peaks, x, size, min_height);
    maxim_remove_close_peaks(locs, n_peaks, x, min_distance);
    if (*n_peaks > max_num) *n_peaks = max_num;
}
