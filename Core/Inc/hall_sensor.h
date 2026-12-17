/**
 * @file    hall_sensor.h
 * @brief   SS495A magnetic field measurement module for STM32F411 (KTDL).
 *          - Timer-triggered ADC1 + DMA2_Stream0 circular oversampling
 *          - Internal VREFINT compensation for true VDDA
 *          - Ratiometric 5V rail compensation (PA1) with clip protection
 *          - Auto-Zero calibration and Type-A noise estimation (sigma)
 */

#ifndef __HALL_SENSOR_H__
#define __HALL_SENSOR_H__

#include "main.h"
#include <stdint.h>

/* ==================== User Calibration Parameters ==================== */
/* Voltage divider R2 (top) / R3 (bottom): V_adc = V_in * R3 / (R2 + R3)
 * Default: R2 = 10k, R3 = 20k -> inverse ratio = (10 + 20) / 20 = 1.5
 * Measure actual resistors with a multimeter and update these values. */
#define HALL_R2_OHM                 10000.0f
#define HALL_R3_OHM                 20000.0f
#define HALL_DIV_RATIO              ((HALL_R2_OHM + HALL_R3_OHM) / HALL_R3_OHM)

/* 5V rail divider on PA1 (change if you use a different divider for PA1) */
#define VS_R2_OHM                   10000.0f
#define VS_R3_OHM                   20000.0f
#define VS_DIV_RATIO                ((VS_R2_OHM + VS_R3_OHM) / VS_R3_OHM)

/* SS495A nominal datasheet values at Vs = 5.0 V, TA = 25 C */
#define HALL_VS_NOMINAL_V           5.0f
#define HALL_SENS_NOMINAL_V_PER_G   0.003125f   /* 3.125 mV/G */
#define HALL_RANGE_GAUSS            670.0f      /* Typical linear range +/-670 G */
#define HALL_SAT_MARGIN_V           0.25f       /* Rail-to-rail swing: 0.2V .. Vs-0.2V */

/* Oversampling: N samples per measurement block at TIM2 = 1 kHz (64 -> 64 ms) */
#define HALL_NUM_CHANNELS           3U          /* CH0 (PA0), CH1 (PA1), VREFINT */
#define HALL_OVERSAMPLE_COUNT       64U
#define HALL_DMA_BUF_LEN            (HALL_NUM_CHANNELS * HALL_OVERSAMPLE_COUNT)

/* 3-sigma outlier rejection filter on PA0 samples (1 = enable, 0 = disable) */
#define HALL_USE_3SIGMA_FILTER      1U
#define HALL_3SIGMA_K               3.0f

/* STM32F411 factory VREFINT calibration (calibrated at VDDA = 3.3 V) */
#define HALL_VREFINT_CAL_ADDR       ((const uint16_t *)0x1FFF7A2AU)
#define HALL_VREFINT_CAL_VREF_V     3.3f
#define HALL_ADC_MAX_COUNTS         4095.0f

/* Measurement result structure */
typedef struct {
    float avg_raw_pa0;      /* Averaged 12-bit code on PA0 (SS495A) */
    float avg_raw_pa1;      /* Averaged 12-bit code on PA1 (5V rail) */
    float avg_raw_vref;     /* Averaged 12-bit code on VREFINT */

    float vdda_v;           /* Computed VDDA supply voltage (V) */
    float vs_v;             /* Measured or nominal 5V sensor supply (V) */
    float vout_v;           /* Reconstructed SS495A output voltage (V) */
    float vout_norm_v;      /* SS495A output normalized to Vs = 5.0 V (V) */

    float b_gauss;          /* Magnetic flux density (Gauss) */
    float b_mt;             /* Magnetic flux density (mT) */

    float sigma_raw_g;      /* Single-sample std dev in Gauss (random noise) */
    float sigma_avg_g;      /* Standard error of the mean (sigma / sqrt(N)) */

    float v0_norm_cal;      /* Auto-zeroed null voltage at Vs = 5.0 V (V) */
    float sens_norm_cal;    /* Calibrated sensitivity at Vs = 5.0 V (V/G) */

    uint8_t saturated;      /* 1 if SS495A output or PA0 ADC is near rails */
    uint8_t vs_clipped;     /* 1 if PA1 ADC clipped/invalid (fallback to 5.0V) */
    uint8_t zeroed;         /* 1 if Auto-Zero completed */
    uint8_t paused;         /* 1 if measurement is paused/stopped */
    uint16_t rejected_cnt;  /* Number of PA0 outliers rejected by 3-sigma filter */
} HallData_t;

/* Public API */
void HallSensor_Init(ADC_HandleTypeDef *hadc, TIM_HandleTypeDef *htim);
void HallSensor_Pause(void);
void HallSensor_Resume(void);
uint8_t HallSensor_IsPaused(void);
uint8_t HallSensor_Process(HallData_t *out);
void HallSensor_AutoZero(uint16_t num_blocks, HallData_t *out);
void HallSensor_SetCalibration(float v0_norm_v, float sens_v_per_g);
void HallSensor_DmaConvCpltCallback(ADC_HandleTypeDef *hadc);

/* Small float formatter (works without -u _printf_float in newlib-nano) */
int HallSensor_FormatFixed(char *buf, int buf_size, float val, uint8_t decimals, uint8_t show_plus);

#endif /* __HALL_SENSOR_H__ */
