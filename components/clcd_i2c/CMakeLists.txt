idf_component_register(
    SRCS "CLCD_I2C.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_i2c freertos log esp_rom
)
