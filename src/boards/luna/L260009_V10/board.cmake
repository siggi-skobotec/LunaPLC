# Copyright (c) 2026
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_SOC_MCXE31B)
    board_runner_args(linkserver "--device=MCXE31B")
	include(${ZEPHYR_BASE}/boards/common/linkserver.board.cmake)
	
elseif(CONFIG_SOC_MIMX8MM6_M4)
    board_set_debugger_ifnset(jlink)
    board_set_flasher_ifnset(jlink)

    board_runner_args(jlink "--device=MIMX8MD6_M4")
    include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)

elseif(CONFIG_SOC_MCXN947)
    board_runner_args(linkserver "--device=MCXN947" "--core=all")
    include(${ZEPHYR_BASE}/boards/common/linkserver.board.cmake)
#elseif(CONFIG_SOC_...)
    # N946-Konfiguration
    
#elseif(CONFIG_SOC_MIMX8ML8_M7)
    # i.MX8M-Plus-M7-Konfiguration    
       
endif()

