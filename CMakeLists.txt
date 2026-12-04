# VSCP energy display demo for the LilyGO T-HMI (ESP32-S3)
cmake_minimum_required(VERSION 3.16)

# Local settings that are not committed (Wi-Fi credentials, broker, ...)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.local")
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.defaults.local")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(vscp-t-hmi-energy)
