cmake_minimum_required(VERSION 3.20)
project(RDR_EasyHerding LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(RDR_EasyHerding SHARED
    src/main.cpp
    src/core/i18n.cpp
    src/core/theme.cpp
    src/core/rdr_natives.cpp
    src/core/draw_primitives.cpp
    src/herding/herd_manager.cpp
    src/overlay/herd_overlay.cpp
)

target_include_directories(RDR_EasyHerding PRIVATE src)

set_target_properties(RDR_EasyHerding PROPERTIES
    OUTPUT_NAME "RDR.EasyHerding"
    SUFFIX ".asi"
    PREFIX ""
)

target_compile_definitions(RDR_EasyHerding PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(RDR_EasyHerding PRIVATE /W4 /O2 /MT)
    target_link_options(RDR_EasyHerding PRIVATE /SUBSYSTEM:WINDOWS)
endif()

target_link_libraries(RDR_EasyHerding PRIVATE
    user32
    gdi32
    gdiplus
    dwmapi
)

add_custom_command(TARGET RDR_EasyHerding POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RDR_EasyHerding>/RDR.EasyHerding/lang"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RDR_EasyHerding>/RDR.EasyHerding/themes"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/config/RDR.EasyHerding.ini"
        "$<TARGET_FILE_DIR:RDR_EasyHerding>/RDR.EasyHerding.ini"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/lang"
        "$<TARGET_FILE_DIR:RDR_EasyHerding>/RDR.EasyHerding/lang"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/themes"
        "$<TARGET_FILE_DIR:RDR_EasyHerding>/RDR.EasyHerding/themes"
)

add_executable(test_easy_herding
    tests/test_easy_herding.cpp
    src/core/i18n.cpp
    src/core/theme.cpp
)

target_include_directories(test_easy_herding PRIVATE src)

target_compile_definitions(test_easy_herding PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    PROJECT_SOURCE_DIR_W=L"${CMAKE_SOURCE_DIR}"
)

if(MSVC)
    target_compile_options(test_easy_herding PRIVATE /W4 /O2 /MT)
endif()
