#include "rf_tx.h"
#include "lmx2571.h"
#include "pe43711.h"
#include "scanner_hw.h"

extern ADC_HandleTypeDef hadc1;

static bool s_on;
static uint32_t s_on_tick;

// keeps the attenuation between our safety minimum (15db) and the max so we never go too loud
static uint8_t clamp_atten(uint8_t qdb)
{
    if (qdb < RF_TX_MIN_ATTEN_QDB) {
        qdb = RF_TX_MIN_ATTEN_QDB;
    }
    if (qdb > PE43711_MAX_QDB) {
        qdb = PE43711_MAX_QDB;
    }
    return qdb;
}

// turns the power amp on in the safe order attenuator max then supply then bias then lower the attenuation
// refuses if the pll isnt locked and starts the 2 minute safety timer
RfTx_Result RfTx_On(uint8_t atten_qdb)
{
    if (s_on) {
        return RfTx_SetAtten(atten_qdb);
    }
    if (!Lmx2571_IsPowered() || !ScannerHW_PllLocked()) {
        return RF_TX_ERR_NOT_LOCKED;
    }

    /* 1. Most attenuation, so the amplifier starts with the smallest input. */
    if (Pe43711_SetQdb(PE43711_MAX_QDB) != HAL_OK) {
        return RF_TX_ERR_BUS;
    }

    /* 2. Supply, then 3. bias enable. */
    HAL_GPIO_WritePin(PA_EN_GPIO_Port, PA_EN_Pin, GPIO_PIN_SET);
    HAL_Delay(RF_TX_PA_EN_SETTLE_MS);
    HAL_GPIO_WritePin(PA_VEN_GPIO_Port, PA_VEN_Pin, GPIO_PIN_SET);
    HAL_Delay(RF_TX_PA_VEN_SETTLE_MS);

    s_on = true;
    s_on_tick = HAL_GetTick();

    /* 4. Down to the requested level (never below the minimum). */
    if (Pe43711_SetQdb(clamp_atten(atten_qdb)) != HAL_OK) {
        RfTx_Off();
        return RF_TX_ERR_BUS;
    }
    return RF_TX_OK;
}

// changes the tx power while on (cant go below the safety min) this is what the am downlink flips back and forth
RfTx_Result RfTx_SetAtten(uint8_t atten_qdb)
{
    const uint8_t qdb = s_on ? clamp_atten(atten_qdb)
                             : (atten_qdb > PE43711_MAX_QDB ? PE43711_MAX_QDB : atten_qdb);
    return Pe43711_SetQdb(qdb) == HAL_OK ? RF_TX_OK : RF_TX_ERR_BUS;
}

// turns the amp off in reverse order attenuator max then bias off then supply off safe to call whenever
void RfTx_Off(void)
{
    (void)Pe43711_SetQdb(PE43711_MAX_QDB);     /* best effort; the pins below are what matter */
    HAL_GPIO_WritePin(PA_VEN_GPIO_Port, PA_VEN_Pin, GPIO_PIN_RESET);
    HAL_Delay(RF_TX_PA_VEN_SETTLE_MS);
    HAL_GPIO_WritePin(PA_EN_GPIO_Port, PA_EN_Pin, GPIO_PIN_RESET);
    s_on = false;
}

// the safety check that runs every loop turns the amp off if its been on 2 min or the pll lost lock
// returns true if it just turned it off
bool RfTx_Poll(void)
{
    if (!s_on) {
        return false;
    }
    if (HAL_GetTick() - s_on_tick >= RF_TX_MAX_ON_MS || !ScannerHW_PllLocked()) {
        RfTx_Off();
        return true;
    }
    return false;
}

// is the amp on rn
bool RfTx_IsOn(void)
{
    return s_on;
}

// how many ms until the safety timer shuts the amp off
uint32_t RfTx_MsLeft(void)
{
    if (!s_on) {
        return 0;
    }
    const uint32_t elapsed = HAL_GetTick() - s_on_tick;
    return elapsed >= RF_TX_MAX_ON_MS ? 0 : RF_TX_MAX_ON_MS - elapsed;
}

// reads the forward power detector with the stm32s own adc raw number not calibrated to dbm yet (0xFFFF if the read failed)
uint16_t RfTx_ReadFwdDetRaw(void)
{
    uint16_t v = 0xFFFFu;
    if (HAL_ADC_Start(&hadc1) == HAL_OK) {
        if (HAL_ADC_PollForConversion(&hadc1, 2u) == HAL_OK) {
            v = (uint16_t)HAL_ADC_GetValue(&hadc1);
        }
        (void)HAL_ADC_Stop(&hadc1);
    }
    return v;
}
