# LunaPLC 0.1.1 - CMakeLists.txt - Iteration 1
# Created: 2026-07-28
# Developed with AI-assisted software engineering tools.
# SPDX-FileCopyrightText: 2026 SkoBoTec UG
# SPDX-License-Identifier: Apache-2.0

target_sources(app PRIVATE
    cTaskManager.cpp
    cPhysical.cpp
)

add_subdirectory(cLunaNamespace)
add_subdirectory(DeSAB)
