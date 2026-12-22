# The PS5 build's stand-in for SDL2: headers only here; ps5/sdl_ps5.c is linked into the app.
set(SDL2_FOUND TRUE)
get_filename_component(_lbp_ps5 "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 INTERFACE IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_lbp_ps5}/sdl")
endif()
set(SDL2_INCLUDE_DIRS "${_lbp_ps5}/sdl")
set(SDL2_LIBRARIES SDL2::SDL2)
