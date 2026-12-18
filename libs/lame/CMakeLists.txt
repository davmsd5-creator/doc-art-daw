# LAME 3.100 (https://lame.sourceforge.io), l'encodeur MP3 de l'export : licence LGPL (voir COPYING).
# Seule la bibliothèque d'encodage (libmp3lame) est fabriquée, sans les optimisations propres à un processeur,
# pour donner le même résultat sur Mac (Intel et Apple Silicon), Windows et Linux.
file(GLOB DOCART_LAME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libmp3lame/*.c")

add_library(docart_lame STATIC ${DOCART_LAME_SOURCES})
target_include_directories(docart_lame
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/libmp3lame")
target_compile_definitions(docart_lame PRIVATE HAVE_CONFIG_H)
set_target_properties(docart_lame PROPERTIES C_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)

if (MSVC)
    target_compile_options(docart_lame PRIVATE /W0 /wd4996)
    target_compile_definitions(docart_lame PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(docart_lame PRIVATE -w)
endif()
