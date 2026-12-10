idf_component_register(SRCS "main.c" "settings.c" "modbus_rtu.c" "meter.c" "controller.c"
                            "relay.c" "ssd1306.c" "wifi.c" "mqtt_manager.c" "webserver.c"
                            "boot_anim.c" "ssd1306_fb.c" "boot_stages.c" "ui_pages.c"
                            "ds1307.c" "power_log.c"
                       INCLUDE_DIRS "."
                       # plancia di Home Assistant servita dalla pagina web (tools/home_assistant/gen_dashboard.py)
                       EMBED_TXTFILES "../../tools/home_assistant/prese_dashboard.yaml"
                                      "../../tools/home_assistant/prese_dashboard.en.yaml")
