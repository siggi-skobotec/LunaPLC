/*
 * board_early_init.c
 *
 *  Created on: 24.06.2026
 *      Author: skoda
 */

 #include "clock_config.h"
 #include "pin_mux.h"
 #if defined(__cplusplus)
 extern "C" {
 #endif
 
	void board_early_init_hook(void)
	{
		BOARD_InitBootClocks();
		BOARD_InitPins();	
	}
	
#if defined(__cplusplus)
}
#endif

