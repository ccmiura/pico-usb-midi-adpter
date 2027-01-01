cmake_minimum_required(VERSION 3.17)

if(NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH "$ENV{PICO_SDK_PATH}")
endif()
if(NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH "$ENV{HOME}/pico-sdk")
endif()
if(NOT PICO_PIO_USB_PATH)
    set(PICO_PIO_USB_PATH "${CMAKE_CURRENT_LIST_DIR}/third_party/Pico-PIO-USB"
        CACHE PATH "Path to Pico-PIO-USB")
endif()

set(PICO_BOARD waveshare_rp2350_usb_a CACHE STRING "RP2350 USB-A board")
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(pico_midi_adapter C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

option(PICO_MIDI_ADAPTER_ENABLE_OLED "Enable the optional I2C OLED status display" ON)

if(NOT EXISTS "${PICO_PIO_USB_PATH}/src/pio_usb.c")
    message(FATAL_ERROR "Pico-PIO-USB not found at ${PICO_PIO_USB_PATH}")
endif()

set(PIO_USB_SOURCE_DIR "${PICO_PIO_USB_PATH}/src")
set(TINYUSB_SOURCE_DIR "${PICO_SDK_PATH}/lib/tinyusb/src")

add_library(pico_pio_usb INTERFACE)
target_sources(pico_pio_usb INTERFACE
    ${PIO_USB_SOURCE_DIR}/pio_usb.c
    ${PIO_USB_SOURCE_DIR}/pio_usb_host.c
    ${PIO_USB_SOURCE_DIR}/pio_usb_device.c
    ${PIO_USB_SOURCE_DIR}/usb_crc.c
)
target_include_directories(pico_pio_usb INTERFACE ${PIO_USB_SOURCE_DIR})
target_compile_definitions(pico_pio_usb INTERFACE PIO_USB_USE_TINYUSB)
target_link_libraries(pico_pio_usb INTERFACE hardware_dma hardware_pio pico_multicore)
pico_generate_pio_header(pico_pio_usb ${PIO_USB_SOURCE_DIR}/usb_tx.pio)
pico_generate_pio_header(pico_pio_usb ${PIO_USB_SOURCE_DIR}/usb_rx.pio)

target_sources(tinyusb_device_base INTERFACE
    ${TINYUSB_SOURCE_DIR}/portable/raspberrypi/pio_usb/dcd_pio_usb.c)
target_sources(tinyusb_host_base INTERFACE
    ${TINYUSB_SOURCE_DIR}/portable/raspberrypi/pio_usb/hcd_pio_usb.c)

add_executable(${PROJECT_NAME} main.c midi_host.c midi_host_descriptor.c midi_profiles.c
    midi_packet_queue.c midi_recovery.c midi_route.c midi_pc_profile.c
    usb_descriptors.c)
if(PICO_MIDI_ADAPTER_ENABLE_OLED)
    target_sources(${PROJECT_NAME} PRIVATE oled.c)
    target_compile_definitions(${PROJECT_NAME} PRIVATE PICO_MIDI_ADAPTER_ENABLE_OLED=1)
endif()
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(${PROJECT_NAME} PRIVATE
    pico_stdlib pico_multicore tinyusb_device tinyusb_host pico_pio_usb)
if(PICO_MIDI_ADAPTER_ENABLE_OLED)
    target_link_libraries(${PROJECT_NAME} PRIVATE hardware_i2c)
endif()
target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall -Wextra
    -Wno-error=shadow
    -Wno-error=cast-align
    -Wno-error=cast-qual
    -Wno-error=redundant-decls
    -Wno-error=sign-conversion
    -Wno-error=conversion
    -Wno-error=sign-compare
    -Wno-error=unused-function
)
pico_add_extra_outputs(${PROJECT_NAME})
