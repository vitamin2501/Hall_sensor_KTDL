/**
 * @file    hall_sensor.c
 * @brief   Implementation of SS495A magnetic field measurement module.
 */

#include "hall_sensor.h"
#include <math.h>
#include <stdio.h>

static ADC_HandleTypeDef *s_hadc = NULL;
static TIM_HandleTypeDef *s_htim = NULL;

/* DMA circular buffer: interleaved [PA0, PA1, VREFINT] x HALL_OVERSAMPLE_COUNT */
static uint16_t s_dma_buf[HALL_DMA_BUF_LEN];

/* Snapshot buffer & accumulators updated atomically in DMA transfer-complete ISR */
static uint16_t s_snap_pa0[HALL_OVERSAMPLE_COUNT];
static volatile uint32_t s_sum_pa1 = 0;
static volatile uint32_t s_sum_vref = 0;
static volatile uint8_t  s_block_ready = 0;

/* Calibration state (normalized to Vs = 5.0 V) */
static float s_v0_norm_cal = 2.500f;
static float s_sens_norm_cal = HALL_SENS_NOMINAL_V_PER_G;
static uint8_t s_zeroed = 0;
static uint8_t s_paused = 0;

void HallSensor_Init(ADC_HandleTypeDef *hadc, TIM_HandleTypeDef *htim)
{
    s_hadc = hadc;
    s_htim = htim;
    s_block_ready = 0;
    s_paused = 0;

    if (s_hadc != NULL) {
        HAL_ADC_Start_DMA(s_hadc, (uint32_t *)s_dma_buf, HALL_DMA_BUF_LEN);
    }
    if (s_htim != NULL) {
        HAL_TIM_Base_Start(s_htim);
    }
}

void HallSensor_Pause(void)
{
    s_paused = 1;
    if (s_htim != NULL) {
        HAL_TIM_Base_Stop(s_htim);
    }
}

void HallSensor_Resume(void)
{
    s_block_ready = 0;
    s_paused = 0;
    if (s_htim != NULL) {
        HAL_TIM_Base_Start(s_htim);
    }
}

uint8_t HallSensor_IsPaused(void)
{
    return s_paused;
}

void HallSensor_SetCalibration(float v0_norm_v, float sens_v_per_g)
{
    s_v0_norm_cal = v0_norm_v;
    if (sens_v_per_g > 0.0001f) {
        s_sens_norm_cal = sens_v_per_g;
    }
    s_zeroed = 1;
}

void HallSensor_DmaConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc != s_hadc || s_block_ready != 0) {
        return;
    }

    uint32_t acc1 = 0;
    uint32_t accv = 0;

    for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
        uint32_t base = i * HALL_NUM_CHANNELS;
        s_snap_pa0[i] = s_dma_buf[base + 0];
        acc1 += s_dma_buf[base + 1];
        accv += s_dma_buf[base + 2];
    }

    s_sum_pa1 = acc1;
    s_sum_vref = accv;
    s_block_ready = 1;
}

uint8_t HallSensor_Process(HallData_t *out)
{
    if (out == NULL || s_paused != 0U || s_block_ready == 0) {
        return 0;
    }

    /* Copy snapshot locally and release ISR slot immediately */
    uint16_t local_pa0[HALL_OVERSAMPLE_COUNT];
    for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
        local_pa0[i] = s_snap_pa0[i];
    }
    uint32_t sum1 = s_sum_pa1;
    uint32_t sumv = s_sum_vref;
    s_block_ready = 0;

    const float n = (float)HALL_OVERSAMPLE_COUNT;

    /* Pass 1: Initial mean & sample std dev on PA0 */
    uint32_t sum0 = 0;
    uint32_t sum0_sq = 0;
    for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
        uint32_t r = local_pa0[i];
        sum0 += r;
        sum0_sq += r * r;
    }
    float mean1 = (float)sum0 / n;
    /* Phuong sai: Var = (1/n)*sum(x_i - mean)^2 = (1/n)*sum(x_i^2) - mean^2
     * (khai trien hang dang thuc: -2*mean^2 + mean^2 = -mean^2, chi can duyet mang 1 lan) */
    float var1 = ((float)sum0_sq / n) - (mean1 * mean1);
    if (var1 < 0.0f) {
        var1 = 0.0f; /* Chan am do sai so lam tron float truoc khi lay can */
    }
    float std1 = sqrtf(var1);

    /* Pass 2: 3-sigma outlier rejection filter */
    float avg0 = mean1;
    float std_raw_counts = std1;
    uint16_t kept_cnt = HALL_OVERSAMPLE_COUNT;
    uint16_t rejected_cnt = 0;

#if (HALL_USE_3SIGMA_FILTER != 0U)
    if (std1 > 0.0f) {
        float threshold = HALL_3SIGMA_K * std1;
        uint32_t f_sum = 0;
        uint32_t f_sum_sq = 0;
        kept_cnt = 0;

        for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
            float diff = (float)local_pa0[i] - mean1;
            if (fabsf(diff) <= threshold) {
                uint32_t r = local_pa0[i];
                f_sum += r;
                f_sum_sq += r * r;
                kept_cnt++;
            }
        }

        if (kept_cnt >= (HALL_OVERSAMPLE_COUNT / 2U)) {
            rejected_cnt = (uint16_t)(HALL_OVERSAMPLE_COUNT - kept_cnt);
            float fk = (float)kept_cnt;
            avg0 = (float)f_sum / fk;
            float f_var = ((float)f_sum_sq / fk) - (avg0 * avg0);
            if (f_var < 0.0f) {
                f_var = 0.0f;
            }
            std_raw_counts = sqrtf(f_var);
        } else {
            /* Guard: if more than half were flagged (e.g. fast step change),
             * keep Pass 1 mean so real magnetic transients are not lost. */
            kept_cnt = HALL_OVERSAMPLE_COUNT;
            rejected_cnt = 0;
        }
    }
#endif

    float avg1 = (float)sum1 / n;
    float avgv = (float)sumv / n;

    out->avg_raw_pa0 = avg0;
    out->avg_raw_pa1 = avg1;
    out->avg_raw_vref = avgv;
    out->rejected_cnt = rejected_cnt;

    /* 1. Compute true VDDA from factory VREFINT calibration */
    float vdda = 3.3f;
    uint16_t vref_cal = *HALL_VREFINT_CAL_ADDR;
    if (avgv > 100.0f && vref_cal > 100U && vref_cal < 4000U) {
        vdda = HALL_VREFINT_CAL_VREF_V * ((float)vref_cal / avgv);
    }
    out->vdda_v = vdda;

    /* 2. Compute sensor 5V rail voltage (PA1) with clip/sanity fallback */
    float vs_v = (avg1 / HALL_ADC_MAX_COUNTS) * vdda * VS_DIV_RATIO;
    uint8_t vs_clipped = 0;
    if (avg1 >= 4090.0f || avg1 < 100.0f || vs_v < 4.0f || vs_v > 6.0f) {
        vs_v = HALL_VS_NOMINAL_V;
        vs_clipped = 1;
    }
    out->vs_v = vs_v;
    out->vs_clipped = vs_clipped;

    /* 3. Compute SS495A output voltage (PA0) */
    float vout_v = (avg0 / HALL_ADC_MAX_COUNTS) * vdda * HALL_DIV_RATIO;
    out->vout_v = vout_v;

    /* 4. Ratiometric normalization to Vs = 5.0 V */
    float vout_norm = vout_v * (HALL_VS_NOMINAL_V / vs_v);
    out->vout_norm_v = vout_norm;

    /* 5. Convert to magnetic flux density */
    float b_gauss = (vout_norm - s_v0_norm_cal) / s_sens_norm_cal;
    out->b_gauss = b_gauss;
    out->b_mt = b_gauss * 0.1f;

    /* 6. Random noise estimation after 3-sigma filter (Type-A uncertainty) */
    float volts_per_count_norm = (vdda / HALL_ADC_MAX_COUNTS) * HALL_DIV_RATIO * (HALL_VS_NOMINAL_V / vs_v);
    out->sigma_raw_g = (std_raw_counts * volts_per_count_norm) / s_sens_norm_cal;
    out->sigma_avg_g = out->sigma_raw_g / sqrtf((float)kept_cnt);

    /* 7. Store active calibration and status flags */
    out->v0_norm_cal = s_v0_norm_cal;
    out->sens_norm_cal = s_sens_norm_cal;
    out->saturated = (avg0 <= 10.0f || avg0 >= 4085.0f ||
                      vout_v <= HALL_SAT_MARGIN_V ||
                      vout_v >= (vs_v - HALL_SAT_MARGIN_V)) ? 1U : 0U;
    out->zeroed = s_zeroed;
    out->paused = s_paused;

    return 1;
}

void HallSensor_AutoZero(uint16_t num_blocks, HallData_t *out)
{
    if (num_blocks == 0) {
        return;
    }

    HallData_t tmp = {0};
    float acc_v0 = 0.0f;
    uint16_t collected = 0;

    while (collected < num_blocks) {
        if (HallSensor_Process(&tmp)) {
            acc_v0 += tmp.vout_norm_v;
            collected++;
        }
    }

    s_v0_norm_cal = acc_v0 / (float)num_blocks;
    s_zeroed = 1;

    if (out != NULL) {
        *out = tmp;
        out->v0_norm_cal = s_v0_norm_cal;
        out->b_gauss = 0.0f;
        out->b_mt = 0.0f;
        out->zeroed = 1;
    }
}

int HallSensor_FormatFixed(char *buf, int buf_size, float val, uint8_t decimals, uint8_t show_plus)
{
    if (buf == NULL || buf_size <= 0) {
        return 0;
    }

    char sign_char = '\0';
    if (val < 0.0f) {
        sign_char = '-';
        val = -val;
    } else if (show_plus) {
        sign_char = '+';
    }

    uint32_t scale = 1U;
    for (uint8_t i = 0; i < decimals; i++) {
        scale *= 10U;
    }

    uint32_t scaled = (uint32_t)(val * (float)scale + 0.5f);
    uint32_t int_part = scaled / scale;
    uint32_t frac_part = scaled % scale;

    if (decimals == 0) {
        if (sign_char != '\0') {
            return snprintf(buf, (size_t)buf_size, "%c%lu", sign_char, (unsigned long)int_part);
        }
        return snprintf(buf, (size_t)buf_size, "%lu", (unsigned long)int_part);
    }

    if (sign_char != '\0') {
        return snprintf(buf, (size_t)buf_size, "%c%lu.%0*lu",
                        sign_char, (unsigned long)int_part, (int)decimals, (unsigned long)frac_part);
    }
    return snprintf(buf, (size_t)buf_size, "%lu.%0*lu",
                    (unsigned long)int_part, (int)decimals, (unsigned long)frac_part);
}
