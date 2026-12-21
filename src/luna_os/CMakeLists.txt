target_sources(app PRIVATE
    cLuna.cpp
    cLunaFatal.cpp
)

add_subdirectory(core)
add_subdirectory(driver)
add_subdirectory(SPS)
add_subdirectory(app)
add_subdirectory(monitor)

add_subdirectory(rtc)
