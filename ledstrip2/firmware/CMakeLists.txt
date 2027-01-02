# Matter battery driver for 4.5 V LED fairy lights, version 2 (ESP32-H2, Thread, ICD)
cmake_minimum_required(VERSION 3.5)

if(NOT DEFINED ENV{ESP_MATTER_PATH})
    message(FATAL_ERROR "Please set ESP_MATTER_PATH to the path of esp-matter repo")
endif(NOT DEFINED ENV{ESP_MATTER_PATH})

# Firmware version. PROJECT_VER_NUMBER must increase with every OTA release (Matter only
# compares the number). Bump it here in the release commit; deliberately no override via -D or
# environment variable, which would stick in the CMake cache and later builds would carry the old version.
set(PROJECT_VER "0.3.11")
set(PROJECT_VER_NUMBER 14)

set(ESP_MATTER_PATH $ENV{ESP_MATTER_PATH})
set(MATTER_SDK_PATH ${ESP_MATTER_PATH}/connectedhomeip/connectedhomeip)

# Older SDKs leak handshake exchanges until the node is unreachable (connectedhomeip #74348)
file(READ "${MATTER_SDK_PATH}/src/messaging/ExchangeHolder.h" exchange_holder)
if(NOT exchange_holder MATCHES "HandleConnectionAttemptComplete")
    message(FATAL_ERROR "Matter SDK too old: update esp-matter to the version in ledstrip/firmware/README.md")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

set(EXTRA_COMPONENT_DIRS
    "${ESP_MATTER_PATH}/examples/common"
    "${MATTER_SDK_PATH}/config/esp32/components"
    "${ESP_MATTER_PATH}/components")

project(ledstrip2)

idf_build_set_property(CXX_COMPILE_OPTIONS "-std=gnu++17;-Os;-DCHIP_HAVE_CONFIG_H;-Wno-overloaded-virtual" APPEND)
idf_build_set_property(C_COMPILE_OPTIONS "-Os" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-format-nonliteral;-Wno-format-security" APPEND)

# Vendor data in Thread's network diagnostics (empty by default); names as in factory/gen_factory.sh
# ("RD:" is mandatory because ESP-IDF builds OpenThread as a reference device)
idf_component_get_property(openthread_lib openthread COMPONENT_LIB)
target_compile_definitions(${openthread_lib} PRIVATE
    "OPENTHREAD_CONFIG_NET_DIAG_VENDOR_NAME=\"RD:Markus Heiden\""
    "OPENTHREAD_CONFIG_NET_DIAG_VENDOR_MODEL=\"LED strip\""
    "OPENTHREAD_CONFIG_NET_DIAG_VENDOR_SW_VERSION=\"${PROJECT_VER}\"")
