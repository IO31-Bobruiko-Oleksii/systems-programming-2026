#include "plat_probe.h"
#include "probe_pins.h"

#ifdef QPF_TRACEPINS
static const uint32_t pin_mask[PLAT_PROBE_COUNT] = {
    0U, PROBE_EVENT_PIN, 0U
};
#else
static const uint32_t pin_mask[PLAT_PROBE_COUNT] = {
    PROBE_T2_PIN, PROBE_EVENT_PIN, PROBE_BUSY_PIN
};
#endif

void plat_probe_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    PROBE_PORT->BSRR = ((uint32_t)(PROBE_T2_PIN | PROBE_EVENT_PIN) << 16U)
                     | (uint32_t)PROBE_BUSY_PIN;
    gpio.Pin = PROBE_T2_PIN | PROBE_BUSY_PIN | PROBE_EVENT_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(PROBE_PORT, &gpio);
}

void plat_probe_set(plat_probe_t probe)
{
    if ((unsigned)probe < (unsigned)PLAT_PROBE_COUNT) {
        PROBE_PORT->BSRR = pin_mask[probe];
    }
}

void plat_probe_clear(plat_probe_t probe)
{
    if ((unsigned)probe < (unsigned)PLAT_PROBE_COUNT) {
        PROBE_PORT->BSRR = pin_mask[probe] << 16U;
    }
}

#ifdef QPF_TRACEPINS
void plat_probe_code(unsigned code)
{
    uint32_t set = (((code & 1U) != 0U) ? (uint32_t)GPIO_PIN_6 : 0U) |
                   (((code & 2U) != 0U) ? (uint32_t)GPIO_PIN_4 : 0U) |
                   (((code & 4U) != 0U) ? (uint32_t)GPIO_PIN_3 : 0U);
    uint32_t all = (uint32_t)(GPIO_PIN_6 | GPIO_PIN_4 | GPIO_PIN_3);

    GPIOB->BSRR = set | ((all & ~set) << 16U);
}
#endif
