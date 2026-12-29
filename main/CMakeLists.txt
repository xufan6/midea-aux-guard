set(GUARD_DIR "../components/midea_aux_guard")
idf_component_register(SRCS "main.cpp" "${GUARD_DIR}/midea.cpp"
    INCLUDE_DIRS "." "${GUARD_DIR}"
    EMBED_TXTFILES "status.html" "join.html" "enroll.html"
    REQUIRES app_update esp_partition esp_driver_gpio esp_driver_tsens esp_driver_usb_serial_jtag esp_event esp_https_server esp_http_client esp_netif
             esp_pm esp_timer esp_wifi lwip mbedtls nvs_flash)
