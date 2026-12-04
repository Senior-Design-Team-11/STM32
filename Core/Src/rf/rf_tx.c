#include "rf_tx.h"
#include "lmx2571.h"
#include "pe43711.h"
#include "scanner_hw.h"

extern ADC_HandleTypeDef hadc1;

static bool s_on;
static uint32_t s_on_tick;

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

/* Entrypoints below select the allowed drive before this common PA sequence. */
static RfTx_Result turn_on(uint8_t atten_qdb)
{
    if (s_on) {
        return Pe43711_SetQdb(atten_qdb) == HAL_OK ? RF_TX_OK : RF_TX_ERR_BUS;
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

    /* 4. Apply the selected level after supply and bias have settled. */
    if (Pe43711_SetQdb(atten_qdb) != HAL_OK) {
        RfTx_Off();
        return RF_TX_ERR_BUS;
    }
    return RF_TX_OK;
}

RfTx_Result RfTx_On(uint8_t atten_qdb)
{
    return turn_on(clamp_atten(atten_qdb));
}

static RfTx_Result turn_on_manual_915(uint8_t atten_qdb)
{
    if (!Lmx2571_IsPowered() || !ScannerHW_PllLocked() || Lmx2571_FrequencyHz() != 915000000u) {
        return RF_TX_ERR_NOT_LOCKED;
    }
    return turn_on(atten_qdb);
}

RfTx_Result RfTx_OnLocate(void)
{
    return turn_on_manual_915(RF_TX_LOCATE_ATTEN_QDB);
}

RfTx_Result RfTx_OnDevReadId(void)
{
    return turn_on_manual_915(RF_TX_DEV_READ_ID_ATTEN_QDB);
}

RfTx_Result RfTx_SetAtten(uint8_t atten_qdb)
{
    const uint8_t qdb = s_on ? clamp_atten(atten_qdb)
                             : (atten_qdb > PE43711_MAX_QDB ? PE43711_MAX_QDB : atten_qdb);
    return Pe43711_SetQdb(qdb) == HAL_OK ? RF_TX_OK : RF_TX_ERR_BUS;
}

void RfTx_Off(void)
{
    (void)Pe43711_SetQdb(PE43711_MAX_QDB);     /* best effort; the pins below are what matter */
    HAL_GPIO_WritePin(PA_VEN_GPIO_Port, PA_VEN_Pin, GPIO_PIN_RESET);
    HAL_Delay(RF_TX_PA_VEN_SETTLE_MS);
    HAL_GPIO_WritePin(PA_EN_GPIO_Port, PA_EN_Pin, GPIO_PIN_RESET);
    s_on = false;
}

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

bool RfTx_IsOn(void)
{
    return s_on;
}

uint32_t RfTx_MsLeft(void)
{
    if (!s_on) {
        return 0;
    }
    const uint32_t elapsed = HAL_GetTick() - s_on_tick;
    return elapsed >= RF_TX_MAX_ON_MS ? 0 : RF_TX_MAX_ON_MS - elapsed;
}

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
