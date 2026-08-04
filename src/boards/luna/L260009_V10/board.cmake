# Copyright (c) 2026
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_SOC_MCXE31B)
    board_runner_args(linkserver "--device=MCXE31B")

#elseif(CONFIG_SOC_...)
    # N946-Konfiguration

#elseif(CONFIG_SOC_...)
    # i.MX8M-Plus-M7-Konfiguration
endif()

include(${ZEPHYR_BASE}/boards/common/linkserver.board.cmake)