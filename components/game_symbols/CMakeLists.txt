idf_component_register(
    SRCS "game_symbols.c"
    INCLUDE_DIRS "include"
    REQUIRES clcd_i2c
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wswitch-enum)
