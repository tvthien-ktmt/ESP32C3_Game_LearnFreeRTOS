idf_component_register(
    SRCS "main.c"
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
    REQUIRES clcd_i2c game_symbols esp_driver_gpio esp_driver_i2c esp_driver_ledc freertos esp_hw_support log nvs_flash
)
