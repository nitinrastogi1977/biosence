#pragma once
// ============================================================
//  algorithm.h — Maxim Integrated SpO2 / Heart-Rate Algorithm
//  Ported from Maxim Integrated AN6428 reference C source.
//  License: Maxim Integrated Products, Inc. open-source licence
//  https://github.com/sparkfun/SparkFun_MAX3010x_Sensor_Library
// ============================================================

#include <Arduino.h>

// ── Algorithm tuning constants ───────────────────────────────
#define MA4_SIZE           4     // 4-point moving-average kernel size
#define HAMMING_ALPHA   0.54f   // Hamming window α (not used in lite version)
#define MIN_HR_BPM        20    // sanity lower bound
#define MAX_HR_BPM       250    // sanity upper bound
#define PEAK_MIN_DISTANCE   4   // minimum inter-peak spacing (samples @ 100 Hz → 25 bpm max)
#define PEAK_HEIGHT_FACTOR  0.6f // peaks must be ≥ 60 % of mean peak height

// ── Public API ──────────────────────────────────────────────

/**
 * @brief Compute SpO2 and heart rate from a filled IR + Red sample buffer.
 *
 * @param ir_buffer         Pointer to 100-sample IR buffer (raw 18-bit MAX30102 counts)
 * @param ir_buffer_length  Must be BUFFER_SIZE (100)
 * @param red_buffer        Pointer to 100-sample Red buffer (same length)
 * @param spo2              [out] Estimated SpO2 in %  (−1 if invalid)
 * @param spo2_valid        [out] 1 = result is valid, 0 = too noisy / no finger
 * @param heart_rate        [out] Estimated heart rate in bpm (−1 if invalid)
 * @param hr_valid          [out] 1 = result is valid
 */
void maxim_heart_rate_and_oxygen_saturation(
    uint32_t *ir_buffer,   int32_t ir_buffer_length,
    uint32_t *red_buffer,
    int32_t  *spo2,        int8_t *spo2_valid,
    int32_t  *heart_rate,  int8_t *hr_valid);

// ── Internal helpers (exposed for unit-testing) ─────────────
void maxim_find_peaks(
    int32_t *locs, int32_t *n_peaks,
    int32_t *x,    int32_t size,
    int32_t min_height, int32_t min_distance, int32_t max_num);

void maxim_peaks_above_min_height(
    int32_t *locs, int32_t *n_peaks,
    int32_t *x,    int32_t size,
    int32_t min_height);

void maxim_remove_close_peaks(
    int32_t *locs, int32_t *n_peaks,
    int32_t *x,    int32_t min_distance);

void maxim_sort_ascend(int32_t *vals, int32_t size);
void maxim_sort_indices_descend(int32_t *x, int32_t *indices, int32_t size);
