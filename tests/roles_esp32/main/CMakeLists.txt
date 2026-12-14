idf_component_register(
    SRCS "role_main_esp32.cpp"
    INCLUDE_DIRS "." "${CMAKE_CURRENT_LIST_DIR}/../../../components/espnow/private_include"
    REQUIRES espnow esp_wifi esp_event esp_netif nvs_flash ed25519
)
