target_sources(app PRIVATE
#    cTaskManager.cpp
#    cPhysical.cpp
)

add_subdirectory(btt6030)
add_subdirectory(l260007_thermocouple)
add_subdirectory(motortech_nox)

if(CONFIG_WS2812_STRIP_SPI)
    target_sources(app PRIVATE neopixel/cNeoPixelStrip.cpp)
endif()

#add_subdirectory(device)
#add_subdirectory(mcu)
#add_subdirectory(naviv)
#add_subdirectory(zephyr)
