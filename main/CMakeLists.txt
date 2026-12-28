idf_component_register(
    SRCS "app_lcd.c" "app_power.c" "app_input.c" "app_storage.c" "main.c"
         "app_meta.c"
         "app_screens.c"
         "game_sound.c"
         "game_rps.c"
         "game_memory.c"
         "game_shooter.c"
         "game_dino.c"
         "game_mole.c"
         "game_rush.c"
         "game_rhythm.c"
         "game_flappy.c"
         "game_slots.c"
    INCLUDE_DIRS "."
    REQUIRES clcd_i2c game_symbols game_logic esp_driver_gpio esp_driver_i2c esp_driver_ledc freertos esp_hw_support esp_pm esp_system log nvs_flash
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wswitch-enum)
