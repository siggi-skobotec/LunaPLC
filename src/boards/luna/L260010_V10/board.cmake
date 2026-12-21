# SPDX-License-Identifier: Apache-2.0

board_runner_args(jlink "--device=MCXA346")
include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)

board_runner_args(linkserver "--device=MCXA346" "--no-erase")
include(${ZEPHYR_BASE}/boards/common/linkserver.board.cmake)
