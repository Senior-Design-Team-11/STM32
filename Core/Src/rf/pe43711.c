#include "pe43711.h"
#include "rf_bus.h"

static uint8_t s_qdb = PE43711_MAX_QDB;    /* power-up state */

HAL_StatusTypeDef Pe43711_SetQdb(uint8_t qdb)
{
    if (qdb > PE43711_MAX_QDB) {
        qdb = PE43711_MAX_QDB;
    }
    const HAL_StatusTypeDef st = RfBus_WriteDsa(qdb & 0x7Fu);
    if (st == HAL_OK) {
        s_qdb = qdb;
    }
    return st;
}

uint8_t Pe43711_Qdb(void)
{
    return s_qdb;
}
