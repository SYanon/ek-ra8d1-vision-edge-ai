/*
 * hal_entry.c - program entry for the bare metal FSP project
 *
 * Reset sequence of the FSP start-up code, shortened:
 *   Reset_Handler -> SystemInit()
 *        clocks, then R_BSP_WarmStart(BSP_WARM_START_POST_CLOCK)
 *        data cache on (BSP property)
 *        R_BSP_WarmStart(BSP_WARM_START_POST_C)        <- pins and SDRAM are set up here
 *        C runtime init (copies .data, clears .bss, also sections placed in SDRAM)
 *   main() in ra_gen/main.c -> hal_entry()
 *
 * The SDRAM controller has to be running before the C runtime touches any
 * section in external memory and before the first frame buffer access, which
 * is why R_BSP_SdramInit() is called from the warm start hook and not from
 * hal_entry().
 *
 * This file must be src/hal_entry.c. The FSP content generator writes an
 * empty hal_entry.c to that place whenever there is none, and a second
 * definition of hal_entry() anywhere else would then stop the link.
 */
#include "hal_data.h"

#include "board/app.h"
#include "board/board.h"

FSP_CPP_HEADER
void R_BSP_WarmStart(bsp_warm_start_event_t event);

FSP_CPP_FOOTER

void hal_entry (void)
{
    board_init();
    app_init();

    while (1)
    {
        app_step();
    }
}

/* Called by the FSP start-up code at several points before main(). */
void R_BSP_WarmStart (bsp_warm_start_event_t event)
{
    if (BSP_WARM_START_POST_C == event)
    {
        /* Apply the pin configuration from the FSP configurator (g_bsp_pin_cfg). */
        R_IOPORT_Open(&IOPORT_CFG_CTRL, &IOPORT_CFG_NAME);

#if BSP_CFG_SDRAM_ENABLED

        /* Start the SDRAM controller and run the power-up sequence of the memory chip. */
        R_BSP_SdramInit(true);
#endif
    }
}
