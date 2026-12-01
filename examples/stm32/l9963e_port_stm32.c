/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * STM32 port (STM32Cube HAL), reference implementation.
 *
 * - SPI: HAL_SPI_TransmitReceive, software chip select on a GPIO (one window per call)
 * - time: DWT cycle counter (Cortex-M3/M4/M7), converted to microseconds
 * - pins: L9963T TXEN, ISOFREQ, DIS as outputs, BNE and FAULT as inputs
 *
 * CubeMX settings for the SPI: master, 8 bit, MSB first, CPOL low, CPHA 2 edge (mode 1),
 * software NSS, prescaler for <= 4 MHz. Adapt the pin defines below to your board.
 * Not compiled in CI (needs the STM32Cube headers of your MCU family).
 */
#include "main.h" /* CubeMX: HAL, GPIO defines, hspi handle */

#include "l9963e/l9963e.h"

extern SPI_HandleTypeDef hspi1;

/* ---- adapt to your board ---------------------------------------------------------- */
#define L9963_CS_PORT GPIOA
#define L9963_CS_PIN GPIO_PIN_4
#define L9963_TXEN_PORT GPIOB
#define L9963_TXEN_PIN GPIO_PIN_0
#define L9963_FREQ_PORT GPIOB
#define L9963_FREQ_PIN GPIO_PIN_1
#define L9963_DIS_PORT GPIOB
#define L9963_DIS_PIN GPIO_PIN_2
#define L9963_BNE_PORT GPIOB
#define L9963_BNE_PIN GPIO_PIN_10
#define L9963_FAULT_PORT GPIOB
#define L9963_FAULT_PIN GPIO_PIN_11
/* ------------------------------------------------------------------------------------ */

static l9963e_status_t stm32_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    HAL_StatusTypeDef st;
    (void)ctx;
    HAL_GPIO_WritePin(L9963_CS_PORT, L9963_CS_PIN, GPIO_PIN_RESET);
    st = HAL_SPI_TransmitReceive(&hspi1, (uint8_t *)tx, rx, (uint16_t)len, 10u);
    HAL_GPIO_WritePin(L9963_CS_PORT, L9963_CS_PIN, GPIO_PIN_SET);
    return (st == HAL_OK) ? L9963E_OK : L9963E_ERR_PORT;
}

/* Microsecond counter that wraps at 2^32 as the library expects. Dividing CYCCNT directly
 * would wrap early (CYCCNT/f), so the cycle delta is accumulated instead. Called often while
 * the library is active; a pause longer than one CYCCNT period (25 s at 168 MHz) only loses
 * idle time, which the library never measures. */
static uint32_t stm32_time_us(void *ctx)
{
    static uint32_t last_cyc = 0u;
    static uint32_t rem = 0u;
    static uint32_t us = 0u;
    const uint32_t per_us = SystemCoreClock / 1000000u;
    const uint32_t now = DWT->CYCCNT;
    (void)ctx;
    rem += now - last_cyc; /* unsigned difference: correct across the CYCCNT wrap */
    last_cyc = now;
    us += rem / per_us;
    rem %= per_us;
    return us;
}

static void stm32_pin_write(void *ctx, l9963e_pin_t pin, bool level)
{
    const GPIO_PinState s = level ? GPIO_PIN_SET : GPIO_PIN_RESET;
    (void)ctx;
    switch (pin) {
    case L9963E_PIN_TXEN: HAL_GPIO_WritePin(L9963_TXEN_PORT, L9963_TXEN_PIN, s); break;
    case L9963E_PIN_ISOFREQ: HAL_GPIO_WritePin(L9963_FREQ_PORT, L9963_FREQ_PIN, s); break;
    case L9963E_PIN_DIS: HAL_GPIO_WritePin(L9963_DIS_PORT, L9963_DIS_PIN, s); break;
    default: break;
    }
}

static bool stm32_pin_read(void *ctx, l9963e_pin_t pin)
{
    (void)ctx;
    switch (pin) {
    case L9963E_PIN_BNE: return HAL_GPIO_ReadPin(L9963_BNE_PORT, L9963_BNE_PIN) == GPIO_PIN_SET;
    case L9963E_PIN_FAULT: return HAL_GPIO_ReadPin(L9963_FAULT_PORT, L9963_FAULT_PIN) == GPIO_PIN_SET;
    default: return false;
    }
}

const l9963e_port_t l9963e_port_stm32 = {
    NULL,            /* ctx */
    stm32_xfer,
    stm32_time_us,
    NULL,            /* delay_us: the library spins on time_us */
    stm32_pin_write,
    stm32_pin_read,
    NULL, NULL,      /* lock/unlock: single thread */
    NULL,            /* log */
    { L9963E_PHY_L9963T, true, true, true, false, true, false },
};

/** Call once before l9963e_init(): enable the cycle counter and set the static pin levels. */
void l9963e_port_stm32_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    HAL_GPIO_WritePin(L9963_CS_PORT, L9963_CS_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(L9963_DIS_PORT, L9963_DIS_PIN, GPIO_PIN_RESET);  /* transceiver on */
    HAL_GPIO_WritePin(L9963_TXEN_PORT, L9963_TXEN_PIN, GPIO_PIN_SET);  /* transmit */
    HAL_GPIO_WritePin(L9963_FREQ_PORT, L9963_FREQ_PIN, GPIO_PIN_RESET); /* slow */
}
