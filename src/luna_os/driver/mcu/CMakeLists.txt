target_sources(app PRIVATE
    cLunaMcu.cpp
    shared/cSharedMemory.cpp
    shared/cSharedMemoryPlatform.cpp
)

#add_subdirectory(device)
#add_subdirectory(mcu)
#add_subdirectory(naviv)
#add_subdirectory(zephyr)



if(CONFIG_SOC_MCXN947_CPU0 OR CONFIG_SOC_MCXN947_CPU1)
  zephyr_linker_sources(SECTIONS shared/shared.ld)
endif()
