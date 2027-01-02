# SPDX-License-Identifier: MPL-2.0
cmake_minimum_required(VERSION 3.14.0)
project(Emu68BootOS4 LANGUAGES C VERSION 0.8)

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CPM-init)
get_verstring(VERSTRING)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/install" CACHE PATH "Install path" FORCE)
endif()

set(PPC_HANDOFF_DIR "" CACHE PATH "Directory containing the PPC build's Emu68Handoff.h")
if(AMIGAOS4 OR PPC_HANDOFF_DIR)
    CPMAddPackage(NAME PowerPCSDK DOWNLOAD_ONLY YES)
endif()

if(AMIGAOS4)
    # Select explicitly for a PC KickLayout without Amiga custom chips.
    set(profile_script "${CMAKE_CURRENT_SOURCE_DIR}/src/ppc/pc-display/profile.ld")
    add_executable(PCDisplay.kmod EXCLUDE_FROM_ALL src/ppc/pc-display/profile.c)
    target_compile_options(PCDisplay.kmod PRIVATE -O2 -ffreestanding -fno-builtin -fno-common -fno-pic -msdata=none
        -fno-unwind-tables -fno-asynchronous-unwind-tables -Wall -Wextra -Werror)
    target_link_options(PCDisplay.kmod PRIVATE -nostdlib -nostartfiles -Wl,--emit-relocs,-e,0 "-Wl,-T${profile_script}")
    set_property(TARGET PCDisplay.kmod APPEND PROPERTY LINK_DEPENDS "${profile_script}")

    add_executable(Emu68Handoff src/ppc/handoff.c)
    target_include_directories(Emu68Handoff PRIVATE
        "${PowerPCSDK_SOURCE_DIR}/ppc/include" "${PowerPCSDK_SOURCE_DIR}/include")
    target_compile_options(Emu68Handoff PRIVATE -O2 -ffreestanding -fno-pic -msdata=none -Wall -Wextra -Werror)
    target_link_options(Emu68Handoff PRIVATE -nostdlib -nostartfiles -Wl,-e,enterKernel,-Ttext,0)
    add_custom_command(TARGET Emu68Handoff POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary -j .text "$<TARGET_FILE:Emu68Handoff>"
        VERBATIM)
    bin_to_header(Emu68Handoff)
    return()
endif()

if(NOT TARGET devicetree)
    CPMGetPackage(devicetree.resource)
endif()

add_executable(Emu68BootOS4 src/main.c src/cd.c src/iso.c src/layout.c src/elf.c src/hunk.c src/memory.c src/data.c src/tree.c)
target_link_libraries(Emu68BootOS4 PRIVATE devicetree)
target_include_directories(Emu68BootOS4 PRIVATE include/private)
target_compile_definitions(Emu68BootOS4 PRIVATE VERSION_STRING="${VERSTRING}")
target_compile_options(Emu68BootOS4 PRIVATE -mcrt=nix20 -Os -Wall -Wextra -Werror)
target_link_options(Emu68BootOS4 PRIVATE -mcrt=nix20 -s)

if(PPC_HANDOFF_DIR)
    if(NOT TARGET neptune)
        CPMAddPackage(NAME NeptuneSDK DOWNLOAD_ONLY YES)
        file(RELATIVE_PATH NEPTUNE_SFD "${CMAKE_CURRENT_SOURCE_DIR}" "${NeptuneSDK_SOURCE_DIR}/neptune.library/neptune.sfd")
        sfdc(${NEPTUNE_SFD})
        target_include_directories(neptune INTERFACE "${NeptuneSDK_SOURCE_DIR}/include")
    endif()

    target_link_libraries(Emu68BootOS4 PRIVATE neptune)
    target_sources(Emu68BootOS4 PRIVATE src/handoff.c src/usb.c "${PPC_HANDOFF_DIR}/Emu68Handoff.h")
    target_include_directories(Emu68BootOS4 PRIVATE "${PPC_HANDOFF_DIR}" "${PowerPCSDK_SOURCE_DIR}/include")
    target_compile_definitions(Emu68BootOS4 PRIVATE ENABLE_PPC_HANDOFF)
endif()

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
install(FILES examples/KickLayout-PC examples/KickLayout-CD DESTINATION Emu68BootOS4/examples)
install(FILES examples/q35-cd/diskboot.config DESTINATION Emu68BootOS4/examples/q35-cd)
install(TARGETS Emu68BootOS4 RUNTIME DESTINATION C)
