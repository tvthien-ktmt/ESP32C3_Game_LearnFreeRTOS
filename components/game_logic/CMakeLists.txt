idf_component_register(
    SRCS "game_logic.c"
    INCLUDE_DIRS "include"
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wextra -Wshadow -Wswitch-enum)
