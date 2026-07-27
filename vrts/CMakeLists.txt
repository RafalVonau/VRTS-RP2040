# VRTOS
add_library(VRTOS_FILES STATIC)

target_sources(VRTOS_FILES PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/vrts.c
        ${CMAKE_CURRENT_SOURCE_DIR}/src/vrts_pendsv.s
        )

target_include_directories(VRTOS_FILES INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        )

#target_compile_definitions(VRTOS_FILES INTERFACE
#            PICO_TIME_DEFAULT_ALARM_POOL_DISABLED=1
#        )

target_link_libraries(VRTOS_FILES PUBLIC
        # port
        pico_stdlib
        hardware_pio
        hardware_spi
        hardware_dma
        hardware_clocks

        #last 3 bytes copied to the end of default mac address
        pico_unique_id

        # vrts
        hardware_exception
        pico_multicore

        )
