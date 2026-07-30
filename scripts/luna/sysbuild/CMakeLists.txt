# LunaRTOS dynamic Sysbuild integration.
#
# The Python manager writes a generated CMake fragment below .luna/ and passes
# its absolute path as LUNA_SYSBUILD_IMAGE_FILE.  Keeping the generated file
# outside the source tree avoids modifying application directories.

if(DEFINED LUNA_SYSBUILD_IMAGE_FILE AND
   NOT "${LUNA_SYSBUILD_IMAGE_FILE}" STREQUAL "")
  if(NOT EXISTS "${LUNA_SYSBUILD_IMAGE_FILE}")
    message(FATAL_ERROR
      "Luna Sysbuild image description does not exist: "
      "${LUNA_SYSBUILD_IMAGE_FILE}")
  endif()

  include("${LUNA_SYSBUILD_IMAGE_FILE}")

  # A full Luna build is intended to be flashable and mergeable.  Force every
  # Zephyr domain to emit an Intel HEX file, including secondary cores.
  function(${SYSBUILD_CURRENT_MODULE_NAME}_pre_cmake)
    cmake_parse_arguments(PRE_CMAKE "" "" "IMAGES" ${ARGN})

    foreach(image ${PRE_CMAKE_IMAGES})
      set_config_bool(${image} CONFIG_BUILD_OUTPUT_HEX y)
    endforeach()
  endfunction()
endif()
