# Controller Bridge for Fire TV - Raspberry Pi Pico 2 W firmware
#
# Needs (paths can be given with -D or as environment variables of the same name):
#   PICO_SDK_PATH      Pico SDK 2.3.1 (with its submodules: tinyusb, btstack, cyw43-driver)
#   BLUEPAD32_ROOT     Bluepad32, develop branch commit 36ece15 (unmodified; patched files are
#                      swapped in from bp32_patches/)
#   PICO_PIO_USB_PATH  Pico-PIO-USB, commit c55e698 (has the RP2350-E9 workaround)
# Build:
#   cmake -G Ninja -B build -DPICO_SDK_PATH=... -DBLUEPAD32_ROOT=... -DPICO_PIO_USB_PATH=...
#   ninja -C build        -> build/controller_bridge.uf2
cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")

foreach(_var BLUEPAD32_ROOT PICO_PIO_USB_PATH)
    if(NOT DEFINED ${_var} AND DEFINED ENV{${_var}})
        set(${_var} $ENV{${_var}})
    endif()
    if(NOT DEFINED ${_var})
        message(FATAL_ERROR "${_var} is not set")
    endif()
    file(TO_CMAKE_PATH "${${_var}}" ${_var})  # Windows paths with backslashes are fine too
endforeach()

include(pico_sdk_import.cmake)
set(BTSTACK_ROOT ${PICO_SDK_PATH}/lib/btstack)

project(controller_bridge C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

add_executable(controller_bridge
    src/main.c
    src/bt_platform.c
    src/bridge_shared.c
    src/bridge_diag.c
    src/usb_device.c
    src/xinput_host.c
    src/players.cpp
    # USB host port through PIO (TinyUSB's driver for it, and Pico-PIO-USB itself)
    ${PICO_TINYUSB_PATH}/src/portable/raspberrypi/pio_usb/hcd_pio_usb.c
    ${PICO_PIO_USB_PATH}/src/pio_usb.c
    ${PICO_PIO_USB_PATH}/src/pio_usb_host.c
    ${PICO_PIO_USB_PATH}/src/usb_crc.c
)

target_include_directories(controller_bridge PRIVATE
    src
    ${BLUEPAD32_ROOT}/src/components/bluepad32/include
    ${PICO_PIO_USB_PATH}/src
)
# Bluepad32 and BTstack look for sdkconfig.h and btstack_config.h on the include path
include_directories(src)
include_directories(${BTSTACK_ROOT}/3rd-party/bluedroid/encoder/include)
include_directories(${BTSTACK_ROOT}/3rd-party/bluedroid/decoder/include)
include_directories(${BTSTACK_ROOT}/src)

target_compile_definitions(controller_bridge PRIVATE PIO_USB_USE_TINYUSB)
# USB serial log port: debugging only, not in the normal build. -DBRIDGE_USB_LOG=ON adds it.
option(BRIDGE_USB_LOG "Add the USB serial log port (debugging only)" OFF)
if(BRIDGE_USB_LOG)
    target_sources(controller_bridge PRIVATE src/usb_log.c)
    target_compile_definitions(controller_bridge PRIVATE USB_DEBUG_SERIAL=1)
endif()
# Host detection (src/host_detect.h): see every USB device event before TinyUSB does
target_link_options(controller_bridge PRIVATE "-Wl,--wrap=dcd_event_handler")
target_compile_options(controller_bridge PRIVATE -Wall -Wno-unused-function)
set_source_files_properties(src/players.cpp PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-rtti")

target_link_libraries(controller_bridge PUBLIC
    pico_stdlib
    pico_multicore
    pico_cyw43_arch_none
    pico_btstack_classic
    pico_btstack_cyw43
    bluepad32
    tinyusb_device
    tinyusb_host
    hardware_dma
    hardware_pio
)

add_subdirectory(${BLUEPAD32_ROOT}/src/components/bluepad32 libbluepad32)

# Patched Bluepad32 files (see the notes at the top of each file)
get_target_property(BP32_SRCS bluepad32 SOURCES)
set(BP32_PATCHED
    "bt/uni_bt_le.c"
    "parser/uni_hid_parser_steam.c"
)
foreach(_f ${BP32_PATCHED})
    list(FIND BP32_SRCS ${_f} _idx)
    if(_idx EQUAL -1)
        message(FATAL_ERROR "Bluepad32 source ${_f} not found; is BLUEPAD32_ROOT the right version?")
    endif()
    list(REMOVE_AT BP32_SRCS ${_idx})
    get_filename_component(_name ${_f} NAME)
    list(APPEND BP32_SRCS ${CMAKE_CURRENT_LIST_DIR}/bp32_patches/${_name})
endforeach()
set_property(TARGET bluepad32 PROPERTY SOURCES ${BP32_SRCS})
target_include_directories(bluepad32 PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)

pico_enable_stdio_usb(controller_bridge 0)
pico_enable_stdio_uart(controller_bridge 1)
pico_add_extra_outputs(controller_bridge)
