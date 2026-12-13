# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14.0)
project(Emu68BootOS4 LANGUAGES C VERSION 0.1)

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CPM-init)
get_verstring(VERSTRING)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/install" CACHE PATH "Install path" FORCE)
endif()

if(NOT TARGET devicetree)
    CPMGetPackage(devicetree.resource)
endif()

add_executable(Emu68BootOS4 src/main.c src/layout.c src/elf.c src/hunk.c src/memory.c src/data.c src/tree.c)
target_link_libraries(Emu68BootOS4 PRIVATE devicetree)
target_include_directories(Emu68BootOS4 PRIVATE include/private)
target_compile_definitions(Emu68BootOS4 PRIVATE VERSION_STRING="${VERSTRING}")
target_compile_options(Emu68BootOS4 PRIVATE -mcrt=nix20 -Os -Wall -Wextra -Werror)
target_link_options(Emu68BootOS4 PRIVATE -mcrt=nix20 -s)

add_executable(CheckData EXCLUDE_FROM_ALL tests/data.c src/data.c src/memory.c)
target_include_directories(CheckData PRIVATE include/private)
target_compile_options(CheckData PRIVATE -mcrt=nix20 -Os -Wall -Wextra -Werror)
target_link_options(CheckData PRIVATE -mcrt=nix20 -s)

add_project_info(
    "Stage an AmigaOS 4 Classic KickLayout on Emu68"
    "marlon@amigadev.com (Marlon Beijer)"
    "util/boot"
    "m68k-amigaos"
)
add_aminet_readme_generator(Emu68BootOS4 "Emu68BootOS4.readme")

install(FILES README.md LICENSE DESTINATION Emu68BootOS4)
install(TARGETS Emu68BootOS4 RUNTIME DESTINATION C)
