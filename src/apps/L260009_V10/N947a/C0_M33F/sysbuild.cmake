# Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0
get_filename_component(luna_src "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set_property(TARGET ${image} PROPERTY LUNA_UPDATE_SET_IDENTITY
    "${luna_src}/boards/luna/L260009_V10/mcxn947/identity-C0_M33F.json")
