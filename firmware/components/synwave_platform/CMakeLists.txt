# SYNWAVE-FIRMWARE - the ESP-IDF side of the controller basics. Not yet run on a board.
# Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

idf_component_register(SRCS "synwave_platform.cpp" "network.cpp" "services.cpp"
                       INCLUDE_DIRS "." "../../../core"
                       REQUIRES nvs_flash app_update esp_http_client
                       PRIV_REQUIRES esp_app_format esp_timer json mbedtls esp_eth esp_netif esp_event esp_http_server esp_driver_uart)
