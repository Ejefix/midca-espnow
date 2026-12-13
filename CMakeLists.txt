cmake_minimum_required(VERSION 3.16)

# Отдельный проект ESP_NOW: прямая прошивка через свой main/.
# Библиотека — components/espnow/ (её же подключают другие прошивки).
# Подпись производителя — компонент ed25519 из D:/MIDCA_IDF/Ed25519/components.

set(EXTRA_COMPONENT_DIRS "D:/MIDCA_IDF/Ed25519/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ESP_NOW)
