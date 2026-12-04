#include "rf_bus.h"

extern SPI_HandleTypeDef hspi3;

#define RF_BUS_TIMEOUT_MS  10u

/* ~100+ ns at 216 MHz. Covers the PE43711's 30 ns LE pulse and 10 ns setup times
 * with lots of margin; the LMX2571 needs even less (p.7). */
// tiny busy wait so the latch pins have time to settle between steps
static void short_delay(void)
{
    for (volatile uint32_t i = 0; i < 16u; i++) {
    }
}

// puts both latch pins in their idle state so neither chip grabs random bits off the shared wires
void RfBus_Init(void)
{
    HAL_GPIO_WritePin(PLL_LE_GPIO_Port, PLL_LE_Pin, GPIO_PIN_SET);         /* LMX2571 ignores the bus */
    HAL_GPIO_WritePin(TX_DSA_LE_GPIO_Port, TX_DSA_LE_Pin, GPIO_PIN_RESET); /* PE43711 latch idle */
}

// sends one 24 bit word to the pll latch low shift it out latch high
HAL_StatusTypeDef RfBus_WritePll(uint32_t word24)
{
    uint8_t b[3] = {
        (uint8_t)(word24 >> 16),     /* R/W + address */
        (uint8_t)(word24 >> 8),      /* data[15:8] */
        (uint8_t)word24,             /* data[7:0] */
    };

    HAL_GPIO_WritePin(PLL_LE_GPIO_Port, PLL_LE_Pin, GPIO_PIN_RESET);
    short_delay();
    /* HAL_SPI_Transmit returns only after the last clock edge (it waits for BSY = 0). */
    const HAL_StatusTypeDef st = HAL_SPI_Transmit(&hspi3, b, sizeof b, RF_BUS_TIMEOUT_MS);
    short_delay();
    HAL_GPIO_WritePin(PLL_LE_GPIO_Port, PLL_LE_Pin, GPIO_PIN_SET);         /* rising edge = latch */
    return st;
}

// sends one 8 bit word to the attenuator flips the bit order first since it wants lsb first then pulses the latch
HAL_StatusTypeDef RfBus_WriteDsa(uint8_t word)
{
    /* The PE43711 wants LSB first but SPI3 sends MSB first, so reverse the bits. */
    uint8_t b = (uint8_t)(__RBIT((uint32_t)word) >> 24);

    HAL_GPIO_WritePin(TX_DSA_LE_GPIO_Port, TX_DSA_LE_Pin, GPIO_PIN_RESET);
    const HAL_StatusTypeDef st = HAL_SPI_Transmit(&hspi3, &b, 1u, RF_BUS_TIMEOUT_MS);
    if (st != HAL_OK) {
        return st;     /* don't latch a partial word */
    }
    short_delay();
    HAL_GPIO_WritePin(TX_DSA_LE_GPIO_Port, TX_DSA_LE_Pin, GPIO_PIN_SET);   /* latch */
    short_delay();
    HAL_GPIO_WritePin(TX_DSA_LE_GPIO_Port, TX_DSA_LE_Pin, GPIO_PIN_RESET);
    return HAL_OK;
}
