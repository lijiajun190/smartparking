idf_component_register(
    SRCS "gateway_app.c" "gateway_link.c" "gateway_commands.c"
         "gateway_telemetry.c" "gateway_ota.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private"
    REQUIRES gateway_common
    PRIV_REQUIRES gateway_platform freertos log)
