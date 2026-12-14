cmake_minimum_required(VERSION 3.16)

# Standalone ESP-IDF test app for the espnow component.
# Uses the local component and the ed25519 component already fetched into
# ../../managed_components, so no network access is needed.
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../components"
    "${CMAKE_CURRENT_LIST_DIR}/../../managed_components"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(espnow_tests)
