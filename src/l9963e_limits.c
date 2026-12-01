/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file l9963e_limits.c
 * @brief Run-time protection limits.
 */
#include "l9963e_internal.h"
#include "l9963e/l9963e_limits.h"
#include "l9963e/l9963e_conv.h"

#define VCELL_MAX_MV (5809u)
#define VSUM_MAX_MV (92959u)

l9963e_status_t l9963e_limits_set_vcell(l9963e_t *h, uint8_t dev, uint16_t ov_mv, uint16_t uv_mv)
{
    uint32_t v;
    l9963e_status_t st;
    if ((h == NULL) || (ov_mv > VCELL_MAX_MV) || ((ov_mv != 0u) && (uv_mv >= ov_mv))) {
        return L9963E_ERR_PARAM;
    }
    v = L9963E_FIELD_VAL(L9963E_VCELL_THRESH_UV_OV_THRESHVCELLOV, l9963e_conv_vcell_thr_code(ov_mv)) |
        L9963E_FIELD_VAL(L9963E_VCELL_THRESH_UV_OV_THRESHVCELLUV, l9963e_conv_vcell_thr_code(uv_mv));
    st = l9963e_reg_write(h, dev, L9963E_REG_VCELL_THRESH_UV_OV, v);
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.vcell.ov_mv = ov_mv;
        h->cfg.vcell.uv_mv = uv_mv;
    }
    return st;
}

l9963e_status_t l9963e_limits_set_vsum(l9963e_t *h, uint8_t dev, uint32_t ov_mv, uint32_t uv_mv)
{
    uint32_t v;
    l9963e_status_t st;
    if ((h == NULL) || (ov_mv > VSUM_MAX_MV) || ((ov_mv != 0u) && (uv_mv >= ov_mv))) {
        return L9963E_ERR_PARAM;
    }
    v = L9963E_FIELD_VAL(L9963E_VBATT_SUM_TH_VBATT_SUM_OV_TH, l9963e_conv_vsum_thr_code(ov_mv)) |
        L9963E_FIELD_VAL(L9963E_VBATT_SUM_TH_VBATT_SUM_UV_TH, l9963e_conv_vsum_thr_code(uv_mv));
    st = l9963e_reg_write(h, dev, L9963E_REG_VBATT_SUM_TH, v);
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.vsum.ov_mv = ov_mv;
        h->cfg.vsum.uv_mv = uv_mv;
    }
    return st;
}

l9963e_status_t l9963e_limits_set_bal_uv(l9963e_t *h, uint8_t dev, uint16_t mv)
{
    l9963e_status_t st;
    if ((h == NULL) || (mv > VCELL_MAX_MV)) {
        return L9963E_ERR_PARAM;
    }
    st = l9963e_reg_update(h, dev, L9963E_REG_FASTCH_BALUV, L9963E_FASTCH_BALUV_VCELL_BAL_UV_DELTA_THR_MSK,
                           L9963E_FIELD_VAL(L9963E_FASTCH_BALUV_VCELL_BAL_UV_DELTA_THR, l9963e_conv_vcell_thr_code(mv)));
    if ((st == L9963E_OK) && (dev == 0u)) {
        h->cfg.vcell.bal_uv_mv = mv;
    }
    return st;
}
