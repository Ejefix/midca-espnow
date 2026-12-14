cmake_minimum_required(VERSION 3.16)

# Multi-board role test app for the classic ESP32 WROOM board (UART console).
# The scenario code is shared with ../roles; only the target/console differs.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components"
    "${CMAKE_CURRENT_LIST_DIR}/../../managed_components"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(espnow_roles_esp32)
