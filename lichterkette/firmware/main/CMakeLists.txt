# Keine REQUIRES-Angabe: die Hauptkomponente sieht damit automatisch alle Komponenten (esp_matter, button, esp_adc, ...)
idf_component_register(SRC_DIRS          "."
                       PRIV_INCLUDE_DIRS  "." "${ESP_MATTER_PATH}/examples/common/utils")

target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
