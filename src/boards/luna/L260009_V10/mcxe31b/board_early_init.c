/*
 * board_early_init.c
 *
 *  Created on: 24.06.2026
 *      Author: skoda
 */

//#include "../mcxe31b/clock_config.h"
//#include "../mcxe31b/pin_mux.h"
 

#if defined(__cplusplus)
 extern "C" {
 #endif
 
 
 #include <zephyr/arch/cpu.h>
 #include <zephyr/devicetree.h>
 #include <zephyr/sys/sys_io.h>


 #define SWT0_NODE DT_NODELABEL(swt_0)
 #define SWT0_CR   0x00U
   
 	void board_early_init_hook(void)
 	{
 		/*
 		 * MAP = 0xff: Zugriff für alle Bus-Master
 		 * WEN = 0:    Watchdog aus
 		 * übrige Felder entsprechen den DTS-Standardwerten
 		 */
 //		sys_write32(0xff000000U,
 //		            DT_REG_ADDR(SWT0_NODE) + SWT0_CR);
 		
 		/*
 		 * Danach deine bisherige Clock- und Pin-Initialisierung.
 		 */
  //		BOARD_InitBootClocks();
  //		BOARD_InitPins();	
 	}
	
#if defined(__cplusplus)
}
#endif

