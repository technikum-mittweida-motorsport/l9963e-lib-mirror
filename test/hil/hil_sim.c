/**
 * HIL target implementation for the host: the "hardware" is the simulator and the
 * operator always answers yes. Keeps test_hil.c compiling and passing on every push.
 */
#include <stdio.h>

#include "hil.h"
#include "l9963e_sim.h"

static l9963e_sim_t s_sim;

const l9963e_port_t *hil_port(void)
{
    return l9963e_sim_port(&s_sim);
}

void hil_prepare(void)
{
    /* every test starts with a freshly powered, sleeping chain */
    l9963e_sim_init(&s_sim, HIL_N_DEVICES, L9963E_PHY_L9963T, true, false);
}

void hil_putc(int c)
{
    (void)putchar(c);
}

int hil_getc(void)
{
    return 'y';
}

int hil_run(void);

int main(void)
{
    return hil_run();
}
