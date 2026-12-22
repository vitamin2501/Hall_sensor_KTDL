/**
 * @file    hall_sensor.h
 * @brief   SS495A magnetic field measurement module for STM32F411 (KTDL).
 *          - Timer-triggered ADC1 + DMA2_Stream0 circular oversampling
 *          - Internal VREFINT compensation for true VDDA
 *          - Auto-Zero calibration and Type-A noise estimation (sigma)
 */

#ifndef __HALL_SENSOR_H__
#define __HALL_SENSOR_H__

#include "main.h"
#include <stdint.h>

/* ==================== User Calibration Parameters ==================== */
/* Cau phan ap R2 (tren) / R3 (duoi): ha ngo ra 0-5 V cua SS495A xuong <= 3.3 V
 * de an toan cho chan ADC STM32: V_adc = V_out * R3 / (R2 + R3).
 * Mac dinh: R2 = 10k, R3 = 20k -> V_adc <= 5 * 20/30 = 3.33 V.
 * HALL_DIV_RATIO la he so nhan nguoc (1.5) de khoi phuc V_out that tu V_adc.
 * Hay do gia tri dien tro thuc te bang VOM va cap nhat hai hang so nay. */
#define HALL_R2_OHM                 10000.0f
#define HALL_R3_OHM                 20000.0f
#define HALL_DIV_RATIO              ((HALL_R2_OHM + HALL_R3_OHM) / HALL_R3_OHM)

/* Thong so danh dinh SS495A (datasheet) tai nguon Vs = 5.0 V, TA = 25 C */
#define HALL_VS_NOMINAL_V           5.0f
#define HALL_SENS_NOMINAL_V_PER_G   0.003125f   /* Do nhay tuyen tinh 3.125 mV/G tai Vs = 5 V */
#define HALL_RANGE_GAUSS            670.0f      /* Dai do tuyen tinh dien hinh +/-670 G */
#define HALL_SAT_MARGIN_V           0.25f       /* Bien bao hoa: ngo ra SS495A chi dao dong 0.2 V .. Vs-0.2 V */

/* Lay mau du (oversampling): moi block gom 64 cap mau xen ke [PA6, VREFINT].
 * O tan so kich mau TIM2 = 1 kHz, moi block tich luy trong 64 * 1 ms = 64 ms. */
#define HALL_NUM_CHANNELS           2U          /* 2 kenh scan: CH6 (PA6), VREFINT */
#define HALL_OVERSAMPLE_COUNT       64U
#define HALL_DMA_BUF_LEN            (HALL_NUM_CHANNELS * HALL_OVERSAMPLE_COUNT) /* 128 phan tu uint16_t */

/* 3-sigma outlier rejection filter on PA6 samples (1 = enable, 0 = disable) */
#define HALL_USE_3SIGMA_FILTER      1U
#define HALL_3SIGMA_K               3.0f

/* Dia chi OTP trong Flash STM32F411 luu ma ADC cua dien ap chuan noi VREFINT
 * duoc nha may ST do san o dung VDDA = 3.3 V -> dung de suy ra VDDA thuc te. */
#define HALL_VREFINT_CAL_ADDR       ((const uint16_t *)0x1FFF7A2AU)
#define HALL_VREFINT_CAL_VREF_V     3.3f
#define HALL_ADC_MAX_COUNTS         4095.0f     /* ADC 12-bit: 2^12 - 1 = 4095 */

/* Measurement result structure */
typedef struct {
    float avg_raw_pa6;      /* Averaged 12-bit code on PA6 (SS495A) */
    float avg_raw_vref;     /* Averaged 12-bit code on VREFINT */

    float vdda_v;           /* Computed VDDA supply voltage (V) */
    float vout_v;           /* Reconstructed SS495A output voltage (V) */

    float b_gauss;          /* Magnetic flux density (Gauss) */
    float b_mt;             /* Magnetic flux density (mT) */

    float sigma_raw_g;      /* Do lech chuan tren 1 mau (G) - muc nhieu ngau nhien */
    float sigma_avg_g;      /* Sai so chuan cua gia tri TB (sigma / sqrt(N)) - giam theo sqrt(N) */

    float v0_norm_cal;      /* Auto-zeroed null voltage at Vs = 5.0 V (V) */
    float sens_norm_cal;    /* Calibrated sensitivity at Vs = 5.0 V (V/G) */

    uint8_t saturated;      /* 1 if SS495A output or PA6 ADC is near rails */
    uint8_t zeroed;         /* 1 if Auto-Zero completed */
    uint8_t paused;         /* 1 if measurement is paused/stopped */
    uint16_t rejected_cnt;  /* Number of PA6 outliers rejected by 3-sigma filter */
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
