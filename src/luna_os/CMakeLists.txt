target_sources(app PRIVATE
    cLuna.cpp
)

add_subdirectory(core)
add_subdirectory(driver)
add_subdirectory(SPS)
add_subdirectory(app)
