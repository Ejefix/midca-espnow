cmake_minimum_required(VERSION 3.16)

# Multi-board role test app: AP (softAP "Asterix"/"09090909"), STA (connected to it)
# and PLAIN (no Wi-Fi precondition) ESP-NOW boards.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components"
    "${CMAKE_CURRENT_LIST_DIR}/../../managed_components"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(espnow_roles)
