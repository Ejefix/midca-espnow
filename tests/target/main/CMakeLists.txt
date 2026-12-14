idf_component_register(
    SRCS
        "test_main.cpp"
        "test_protocol.cpp"
        "test_services.cpp"
        "test_wifi.cpp"
        "test_lifecycle.cpp"
    INCLUDE_DIRS "." "${CMAKE_CURRENT_LIST_DIR}/../../../components/espnow/private_include"
    REQUIRES espnow ed25519
)
