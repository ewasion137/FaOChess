cmake_minimum_required(VERSION 3.16)
project(FaOChess LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(SOL_DIR "${CMAKE_SOURCE_DIR}/third_party/solsticesfg")

set(FAO_SOURCES
    core/fao_board.c
    core/fao_bot.c
    client/sol_impl.c
    client/main.c
    client/ui/fao_icons.c
    client/ui/fao_widgets.c
    client/ui/fao_menu.c
    client/ui/fao_pieces.c
    client/ui/fao_game.c
    client/ui/fao_analysis.c
        client/engine/fao_uci.c
        client/svg/svg.c
    core/fao_review.c
    client/ui/fao_grade_icons.c
    client/ui/fao_settings.c
    "${SOL_DIR}/gpu/sol_gpu.c"
)

if(WIN32)
  list(APPEND FAO_SOURCES
        "${SOL_DIR}/windows/sol_backend_win32.c"
        "${SOL_DIR}/gpu/sol_gpu_d3d11.c"
        "${SOL_DIR}/gpu/sol_gpu_wgl.c"
    )
elseif(APPLE)
  enable_language(OBJC)
  list(APPEND FAO_SOURCES
        "${SOL_DIR}/macos/sol_backend_cocoa.m"
        "${SOL_DIR}/gpu/sol_gpu_metal.m"
    )
elseif(ANDROID)
  list(APPEND FAO_SOURCES
        "${SOL_DIR}/android/sol_backend_android.c"
        "${SOL_DIR}/gpu/sol_gpu_gl.c"
        "${SOL_DIR}/gpu/sol_gpu_egl.c"
    )
else()
  list(APPEND FAO_SOURCES
        "${SOL_DIR}/linux/sol_backend_x11.c"
        "${SOL_DIR}/gpu/sol_gpu_gl.c"
        "${SOL_DIR}/gpu/sol_gpu_glx.c"
    )
endif()

add_executable(faochess ${FAO_SOURCES})

target_include_directories(faochess PRIVATE
    "${CMAKE_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/client"
    "${CMAKE_SOURCE_DIR}/core"
    "${SOL_DIR}"
    "${SOL_DIR}/gpu"
)

if(MSVC)
  target_compile_options(faochess PRIVATE /W4 /utf-8)
  target_compile_definitions(faochess PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(faochess PRIVATE -Wall -Wextra)
endif()

if(WIN32)
  target_link_libraries(faochess PRIVATE user32 gdi32 shell32 d3d11 dxgi opengl32)
  if(MSVC)
    set_property(TARGET faochess PROPERTY WIN32_EXECUTABLE TRUE)
    target_link_options(faochess PRIVATE /ENTRY:mainCRTStartup)
  endif()
elseif(APPLE)
  target_link_libraries(faochess PRIVATE
        "-framework Cocoa" "-framework Metal" "-framework QuartzCore")
elseif(ANDROID)
  target_link_libraries(faochess PRIVATE android log EGL GLESv3 m)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(faochess PRIVATE X11 Xext GL m dl Threads::Threads)
endif()

# Копируем assets рядом с бинарником после сборки
add_custom_command(TARGET faochess POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:faochess>/assets"
    COMMENT "Copying assets next to faochess binary..."
)
