idf_component_register(
    SRCS "main.c" "game_rps.c" "game_memory.c" "game_shooter.c"
    INCLUDE_DIRS "."
    REQUIRES clcd_i2c game_symbols esp_driver_gpio esp_driver_i2c freertos esp_hw_support log
)
