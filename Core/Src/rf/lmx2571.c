#include "lmx2571.h"
#include "lmx2571_regs.h"
#include "rf_bus.h"
#include "scanner_hw.h"

static bool s_powered;
static uint32_t s_rf_hz;

// sends a list of register writes to the pll one after another stops if any of them fail
static HAL_StatusTypeDef write_all(const lmx2571_write_t *w, unsigned n)
{
    for (unsigned k = 0; k < n; k++) {
        if (RfBus_WritePll(lmx2571_word(w[k])) != HAL_OK) {
            return HAL_ERROR;
        }
    }
    return HAL_OK;
}

// waits for the pll lock pin to go high gives up after 20ms
static HAL_StatusTypeDef wait_lock(void)
{
    const uint32_t t0 = HAL_GetTick();
    while (!ScannerHW_PllLocked()) {
        if (HAL_GetTick() - t0 > LMX2571_LOCK_TIMEOUT_MS) {
            return HAL_TIMEOUT;
        }
    }
    return HAL_OK;
}

// turns the pll on resets it writes every register for the freq we want then waits for it to lock
// after this the carrier is actually being made (but the pa is still off)
HAL_StatusTypeDef Lmx2571_PowerUp(uint32_t rf_hz)
{
    lmx2571_cfg_t cfg;
    lmx2571_write_t w[LMX2571_INIT_WRITES];
    lmx2571_default_cfg(&cfg, rf_hz);
    if (!lmx2571_build_init(&cfg, w)) {
        return HAL_ERROR;
    }

    /* Datasheet 7.5.1: CE high, wait 100 us for the internal LDOs.
     * The 40 MHz reference (X1) runs whenever the RF board has power. */
    RfBus_Init();
    HAL_GPIO_WritePin(PLL_CE_GPIO_Port, PLL_CE_Pin, GPIO_PIN_SET);
    HAL_Delay(2);                       /* HAL_Delay(1) can be as short as 0 ms */
    s_powered = true;
    s_rf_hz = 0;

    /* Reset every register to POR, then program R60 ... R0 (R0 starts calibration). */
    if (RfBus_WritePll(lmx2571_word((lmx2571_write_t){0, LMX2571_R0_RESET})) != HAL_OK ||
        write_all(w, LMX2571_INIT_WRITES) != HAL_OK) {
        return HAL_ERROR;
    }

    const HAL_StatusTypeDef st = wait_lock();
    if (st == HAL_OK) {
        s_rf_hz = rf_hz;
    }
    return st;
}

// retunes while its already on only writes the 4 registers that set frequency so its quick (locate hops with this)
HAL_StatusTypeDef Lmx2571_SetFrequency(uint32_t rf_hz)
{
    lmx2571_write_t w[LMX2571_FREQ_WRITES];
    if (!s_powered || !lmx2571_build_freq(rf_hz, w)) {
        return HAL_ERROR;
    }
    if (write_all(w, LMX2571_FREQ_WRITES) != HAL_OK) {
        return HAL_ERROR;
    }
    const HAL_StatusTypeDef st = wait_lock();
    s_rf_hz = (st == HAL_OK) ? rf_hz : 0;
    return st;
}

// pulls the chip enable pin low so the pll and both its outputs go off
void Lmx2571_PowerDown(void)
{
    HAL_GPIO_WritePin(PLL_CE_GPIO_Port, PLL_CE_Pin, GPIO_PIN_RESET);
    s_powered = false;
    s_rf_hz = 0;
}

// is the pll on rn
bool Lmx2571_IsPowered(void)
{
    return s_powered;
}

// what freq were locked at (0 if its off or didnt lock)
uint32_t Lmx2571_FrequencyHz(void)
{
    return s_rf_hz;
}
