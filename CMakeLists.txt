# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.18)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico_w CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(PicoToyCam C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# Fetch carlk3/no-OS-FatFS-SD-SDIO-SPI-RPi-Pico for microSD FatFs support
include(FetchContent)
FetchContent_Declare(
    no_os_fatfs
    GIT_REPOSITORY https://github.com/carlk3/no-OS-FatFS-SD-SDIO-SPI-RPi-Pico.git
    GIT_TAG        d5e453404cdbfaa55ab30d285b6ab0b730e84a05
    SOURCE_SUBDIR  src
)
FetchContent_MakeAvailable(no_os_fatfs)

add_executable(PicoToyCam
    src/main.c
    src/sd_hw_config.c
    src/rtc_pcf8523.c
    src/cam_ov5642.c
    src/cam_ov5642_regs.c
    src/photo_storage.c
    src/mode_switch.c
    src/serial_input.c
    src/shutter_button.c
    src/dhcp_server.c
    src/wifi_manager.c
    src/web_server.c
)

target_compile_options(PicoToyCam PRIVATE
    -Wall
    -Wextra
)

target_compile_definitions(PicoToyCam PRIVATE
    CYW43_HOST_NAME="picotoycam"
)

pico_set_program_name(PicoToyCam "PicoToyCam")
pico_set_program_version(PicoToyCam "0.1")

# Enable USB CDC stdio for diagnostic logging (UART disabled)
pico_enable_stdio_uart(PicoToyCam 0)
pico_enable_stdio_usb(PicoToyCam 1)

target_include_directories(PicoToyCam PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/src
)

target_link_libraries(PicoToyCam
    pico_stdlib
    pico_cyw43_arch_lwip_poll
    pico_lwip_mdns
    hardware_spi
    hardware_i2c
    no-OS-FatFS-SD-SDIO-SPI-RPi-Pico
)

pico_add_extra_outputs(PicoToyCam)
