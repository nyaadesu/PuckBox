idf_component_register(
  SRCS "app_main.cpp" "event_log.cpp" "radio.cpp"
       "../controllers/bluetooth.cpp" "../console/usb.cpp" "../console/wake.cpp"
       "../config/config_service.cpp" "../config/updater.cpp"
  INCLUDE_DIRS "." "../common" "../controllers" "../translate" "../console" "../config"
  PRIV_REQUIRES app_update bt espcoredump esp_app_format mbedtls tinyusb nvs_flash esp_partition esp_timer esp_driver_gpio esp_hw_support)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
