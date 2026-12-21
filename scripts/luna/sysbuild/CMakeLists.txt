# Luna-PLC dynamic Sysbuild integration.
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
    # One fresh signed cohort per full configuration, shared by all opted-in
    # application images. A core-only build cannot accidentally impersonate it.
    string(RANDOM LENGTH 32 ALPHABET 0123456789abcdef cohort)
    set(cohort_file "${CMAKE_BINARY_DIR}/luna-firmware-set.bin")
    file(WRITE "${cohort_file}" "${cohort}")
    foreach(image ${PRE_CMAKE_IMAGES})
      get_target_property(identity ${image} LUNA_UPDATE_SET_IDENTITY)
      if(identity)
        file(READ "${identity}" metadata)
        string(JSON cid GET "${metadata}" class_uuid)
        set_config_string(${image} CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS
          "--cid ${cid} --custom-tlv-file 0xa0 '${identity}' --custom-tlv-file 0xa1 '${cohort_file}'")
      endif()
    endforeach()
  endfunction()
endif()
