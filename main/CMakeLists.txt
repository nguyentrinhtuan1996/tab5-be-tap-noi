file(GLOB FONT_SRCS "fonts/*.c")
idf_component_register(
    SRCS "main.c" "audio.c" "content.c" "ui.c" ${FONT_SRCS}
    INCLUDE_DIRS ".")
