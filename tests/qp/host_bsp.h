#ifndef HOST_BSP_H
#define HOST_BSP_H

#include <stdint.h>

#define HOST_HZ        12000000U
#define HOST_PER_MS    (HOST_HZ / 1000U)

void host_start(void);
void host_run(void);
void host_advance_ms(uint32_t ms);
void host_type(const char *text);
void host_press_button(void);
uint32_t host_now_cycles(void);

unsigned host_pool_min(unsigned pool);

#endif /* HOST_BSP_H */
