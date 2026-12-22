/**
 * @file    hall_sensor.c
 * @brief   Implementation of SS495A magnetic field measurement module.
 */

#include "hall_sensor.h"
#include <math.h>
#include <stdio.h>

static ADC_HandleTypeDef *s_hadc = NULL;
static TIM_HandleTypeDef *s_htim = NULL;

/* Bo dem DMA vong tron (circular): luu xen ke [PA6_0, VREF_0, PA6_1, VREF_1, ...]
 * tong cong HALL_OVERSAMPLE_COUNT = 64 cap mau (128 phan tu uint16_t). */
static uint16_t s_dma_buf[HALL_DMA_BUF_LEN];

/* Co che double-buffer don gian + co volatile de dong bo giua ngat DMA (ISR) va main:
 * - ISR chi ghi vao s_snap_pa6/s_sum_vref khi s_block_ready == 0, roi bat co len 1.
 * - main chi doc khi co == 1, copy sang bien cuc bo roi ha co ve 0 ngay.
 * Nho vay tranh duoc torn read (doc nua block cu, nua block moi bi DMA ghi de). */
static uint16_t s_snap_pa6[HALL_OVERSAMPLE_COUNT];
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
        /* Phai bat ADC + DMA truoc de san sang don xung kich (trigger) dau tien tu TIM2 */
        HAL_ADC_Start_DMA(s_hadc, (uint32_t *)s_dma_buf, HALL_DMA_BUF_LEN);
    }
    if (s_htim != NULL) {
        /* Bat TIM2 de bat dau phat xung TRGO 1 kHz kich ADC lay mau dinh ky */
        HAL_TIM_Base_Start(s_htim);
    }
}

void HallSensor_Pause(void)
{
    s_paused = 1;
    if (s_htim != NULL) {
        /* Chi can dung TIM2 de ngat xung kich ADC; DMA van giu nguyen cau hinh */
        HAL_TIM_Base_Stop(s_htim);
    }
}

void HallSensor_Resume(void)
{
    s_block_ready = 0; /* Bo qua block cu con sot truoc khi tiep tuc */
    s_paused = 0;
    if (s_htim != NULL) {
        /* Khoi dong lai TIM2 de noi lai nhip lay mau ma khong can init lai DMA */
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
    /* Chay moi 64 ms khi DMA ghi day 128 half-word.
     * Neu s_block_ready != 0 (main chua xu ly xong block truoc) thi bo qua
     * de khong ghi de len s_snap_pa6 dang duoc main doc. */
    if (hadc != s_hadc || s_block_ready != 0) {
        return;
    }

    uint32_t accv = 0;

    /* Tach du lieu xen ke tu buffer DMA: [base + 0] = PA6, [base + 1] = VREFINT */
    for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
        uint32_t base = i * HALL_NUM_CHANNELS;
        s_snap_pa6[i] = s_dma_buf[base + 0];
        accv += s_dma_buf[base + 1]; /* VREFINT chi can tong de tinh trung binh */
    }

    s_sum_vref = accv;
    s_block_ready = 1; /* Bao hieu cho main da co 1 block du lieu tron ven */
}

uint8_t HallSensor_Process(HallData_t *out)
{
    if (out == NULL || s_paused != 0U || s_block_ready == 0) {
        return 0;
    }

    /* Copy snapshot sang mang cuc bo roi ha co s_block_ready = 0 ngay lap tuc
     * de giai phong slot cho ngat DMA ke tiep ghi du lieu moi (giam nguy co mat block). */
    uint16_t local_pa6[HALL_OVERSAMPLE_COUNT];
    for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
        local_pa6[i] = s_snap_pa6[i];
    }
    uint32_t sumv = s_sum_vref;
    s_block_ready = 0;

    const float n = (float)HALL_OVERSAMPLE_COUNT;

    /* Pass 1: Initial mean & sample std dev on PA6 */
    uint32_t sum0 = 0;
    uint32_t sum0_sq = 0;
    for (uint32_t i = 0; i < HALL_OVERSAMPLE_COUNT; i++) {
        uint32_t r = local_pa6[i];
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

    /* Pass 2: Bo loc loai ngoai lai 3-sigma (outlier rejection).
     * Cac mau bi nhieu xung (EMI, switching) nam ngoai [mean1 - 3*std1, mean1 + 3*std1]
     * se bi loai bo truoc khi tinh lai trung binh va do lech chuan. */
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
            float diff = (float)local_pa6[i] - mean1;
            if (fabsf(diff) <= threshold) {
                uint32_t r = local_pa6[i];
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
            /* Co che bao ve (guard): neu qua nua so mau bi danh dau ngoai lai
             * (vi du tu truong thay doi dot ngot / step change), giu nguyen
             * ket qua Pass 1 de khong loc nham bien thien that cua tin hieu. */
            kept_cnt = HALL_OVERSAMPLE_COUNT;
            rejected_cnt = 0;
        }
    }
#endif

    float avgv = (float)sumv / n;

    out->avg_raw_pa6 = avg0;
    out->avg_raw_vref = avgv;
    out->rejected_cnt = rejected_cnt;

    /* 1. Tinh VDDA thuc te tu VREFINT_CAL nha may:
     * Dien ap chuan noi VREFINT (~1.21 V) gan nhu co dinh, nen ma ADC doc duoc
     * ti le nghich voi VDDA: avgv / vref_cal = 3.3 / VDDA => VDDA = 3.3 * vref_cal / avgv.
     * Bu duoc sai so khi nguon 3.3 V bi sut ap hoac dao dong. */
    float vdda = 3.3f;
    uint16_t vref_cal = *HALL_VREFINT_CAL_ADDR;
    if (avgv > 100.0f && vref_cal > 100U && vref_cal < 4000U) {
        vdda = HALL_VREFINT_CAL_VREF_V * ((float)vref_cal / avgv);
    }
    out->vdda_v = vdda;

    /* 2. Khoi phuc dien ap ngo ra that cua SS495A:
     * Doi ma ADC 12-bit sang dien ap tai chan PA6 roi nhan nguoc he so cau phan ap. */
    float vout_v = (avg0 / HALL_ADC_MAX_COUNTS) * vdda * HALL_DIV_RATIO;
    out->vout_v = vout_v;

    /* 3. Quy doi dien ap sang mat do tu thong B:
     * Tru dien ap diem 0 (V0 da auto-zero), chia cho do nhay (V/G); 1 mT = 10 G. */
    float b_gauss = (vout_v - s_v0_norm_cal) / s_sens_norm_cal;
    out->b_gauss = b_gauss;
    out->b_mt = b_gauss * 0.1f;

    /* 4. Uoc luong nhieu ngau nhien (do bat dinh loai A - Type-A uncertainty):
     * Quy doi do lech chuan sau loc 3-sigma tu count sang Gauss;
     * sai so chuan cua gia tri trung binh giam theo sqrt(so mau giu lai). */
    float volts_per_count = (vdda / HALL_ADC_MAX_COUNTS) * HALL_DIV_RATIO;
    out->sigma_raw_g = (std_raw_counts * volts_per_count) / s_sens_norm_cal;
    out->sigma_avg_g = out->sigma_raw_g / sqrtf((float)kept_cnt);

    /* 5. Luu trang thai hieu chuan va phat hien bao hoa (ADC sat 0/4095 hoac Vout sat 0/5 V) */
    out->v0_norm_cal = s_v0_norm_cal;
    out->sens_norm_cal = s_sens_norm_cal;
    out->saturated = (avg0 <= 10.0f || avg0 >= 4085.0f ||
                      vout_v <= HALL_SAT_MARGIN_V ||
                      vout_v >= (HALL_VS_NOMINAL_V - HALL_SAT_MARGIN_V)) ? 1U : 0U;
    out->zeroed = s_zeroed;
    out->paused = s_paused;

    return 1;
}

/* Gom trung binh num_blocks block lien tiep tai trang thai B = 0 de do V0 thuc te,
 * triet tieu sai so offset cua SS495A, sai so dien tro cau phan ap va tu truong nen. */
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
            acc_v0 += tmp.vout_v;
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

/* Tu dinh dang float thanh phan nguyen + phan thap phan de dung voi snprintf
 * ma khong can bat co "-u _printf_float" trong newlib-nano (tiet kiem nhieu Flash). */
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
