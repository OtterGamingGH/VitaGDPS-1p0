cmake_minimum_required(VERSION 3.14)

if (NOT DEFINED ENV{VITASDK} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  message(FATAL_ERROR "Please define VITASDK env var to point to your SDK path or set CMAKE_TOOLCHAIN_FILE.")
endif ()

set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "Toolchain file")

project(gd1_loader C CXX ASM)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include("${VITASDK}/share/vita.cmake" REQUIRED)

# Vita application configuration
set(VITA_APP_NAME "VitaGDPS-1p0")
set(VITA_TITLEID "GDAS00001")
set(VITA_VPKNAME "VitaGDPS-1p0")
set(VITA_VERSION "01.10")
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")

# Optional: used for "send" and "dump" targets
set(PSVITAIP "192.168.0.198" CACHE STRING "PSVita IP (for FTP access)")
set(PARSECOREPATH "$ENV{PARSECOREPATH}" CACHE STRING "vita-parse-core main.py")

# Game-specific definitions
set(DATA_PATH "ux0:data/vitagdps/") # Path to data (with trailing /)
set(SO_PATH "${DATA_PATH}libgame.so") # Path to .so
add_definitions(-DDATA_PATH="${DATA_PATH}" -DSO_PATH="${SO_PATH}")
option(GD1_COMPAT_RENDERER "Use the VM allocator and GLES configuration verified on a retail Vita" ON)
option(VITA3K_TEST "Enable the emulator's file-based input and capture hooks" OFF)
if(GD1_COMPAT_RENDERER OR VITA3K_TEST)
  add_definitions(-DGD1_COMPAT_RENDERER)
endif()
if(VITA3K_TEST)
  add_definitions(-DVITA3K_TEST)
endif()

# Port type
option(NDK_PORT "This should be on if the game is done with Android NDK (has an android_main entry point)" OFF)
if (NDK_PORT)
  add_definitions(-DNDK_PORT)
endif()

option(USE_SCELIBC_IO "Use SceLibcBridge for IO and some other std functions" OFF)
if (USE_SCELIBC_IO)
  add_definitions(-DUSE_SCELIBC_IO)
endif()

set(SHADER_FORMAT "GLSL") # Preferred shader format (one of 'GLSL', 'CG', 'GXP')
if (${SHADER_FORMAT} STREQUAL "GLSL")
  add_definitions(-DUSE_GLSL_SHADERS)
elseif (${SHADER_FORMAT} STREQUAL "CG")
  add_definitions(-DUSE_CG_SHADERS)
elseif (${SHADER_FORMAT} STREQUAL "GXP")
  add_definitions(-DUSE_GXP_SHADERS)
else()
  message(FATAL_ERROR "SHADER_FORMAT option can only be one of: 'GLSL', 'CG', 'GXP'")
endif()

set(valid_dump_formats GLSL CG)
option(DUMP_COMPILED_SHADERS "When using GLSL or CG shader format, cache compiled shaders on disk" OFF)
if (DUMP_COMPILED_SHADERS)
  if (SHADER_FORMAT IN_LIST valid_dump_formats)
    add_definitions(-DDUMP_COMPILED_SHADERS)
  else()
    message(WARNING "DUMP_COMPILED_SHADERS has no effect for the chosen shader format ${SHADER_FORMAT}")
  endif()
endif()

# Unique debug definition for loader's logging to not interfere with anything
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_definitions(-DDEBUG_SOLOADER)
  # Uncomment this for verbose FalsoJNI logging:
  #add_definitions(-DFALSOJNI_DEBUGLEVEL=0)
  # Uncomment this for OpenGL logging:
  #add_definitions(-DDEBUG_OPENGL)
  # Uncomment this for so_util logging:
  #add_definitions(-DSO_UTIL_VERBOSE=1)
  # Uncomment this for verbose FalsoNDK logging (separate things):
  #add_definitions(-DDEBUG_POLL_AND_WAKE=1)
  #add_definitions(-DDEBUG_EPOLL=1)
  #add_definitions(-DDEBUG_PIPEFD=1)
  #add_definitions(-DDEBUG_CALLBACKS=1)
  # Space-separated flags passed to vitaGL
  set(VITAGL_MAKE_FLAGS "SOFTFP_ABI=1 HAVE_SHADER_CACHE=1 NO_SPLASHSCREEN=1 TEST=1 LOG_ERRORS=1")
else()
  # Space-separated flags passed to vitaGL
  set(VITAGL_MAKE_FLAGS "SOFTFP_ABI=1 HAVE_SHADER_CACHE=1 NO_SPLASHSCREEN=1 NO_DEBUG=1")
endif()

if(GD1_COMPAT_RENDERER OR VITA3K_TEST)
  string(APPEND VITAGL_MAKE_FLAGS " EMULATOR_SOFTFP_IMPORTS=1 HAVE_VITA3K_SUPPORT=1")
endif()

# makes sincos, sincosf, etc. visible
add_definitions(-D_GNU_SOURCE -D__POSIX_VISIBLE=999999)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -mfloat-abi=softfp -std=gnu11 -Wno-deprecated")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wl,-q -mfloat-abi=softfp -std=gnu++20 -Wno-write-strings -Wno-psabi")

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O1 -g3")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O1 -g3")
else ()
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O3 -g0")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O3 -g0")
endif()

set(SOURCES
    source/main.c
    source/dynlib.c
    source/java.c
    source/audio.c
    source/android_compat.c
    source/patch.c
    source/trophies.c
    source/diagnostics.c
    source/levels.c
    source/share.c
    source/reimpl/bits/_ctype.c
    source/reimpl/errno.c
    source/reimpl/io.c
    source/reimpl/log.c
    source/reimpl/mem.c
    source/reimpl/pthr.c
    source/reimpl/sys.c
    source/reimpl/time64.c
    source/utils/dialog.c
    source/utils/glutil.c
    source/utils/init.c
    source/utils/logger.c
    source/utils/settings.c
    source/utils/utils.c
    lib/falso_jni/FalsoJNI.c
    lib/falso_jni/FalsoJNI_ImplBridge.c
    lib/falso_jni/FalsoJNI_Logger.c
    lib/falso_jni/converter.c
    lib/sha1/sha1.c
    lib/fios/fios.c
    lib/so_util/so_util.c)

if(NOT NDK_PORT)
list(APPEND SOURCES
  source/reimpl/asset_manager.cpp
  source/reimpl/controls.c
  source/reimpl/controls.h)
endif()

if(NOT GD1_COMPAT_RENDERER AND NOT VITA3K_TEST)
  list(APPEND SOURCES source/kubridge_memprotect.S)
  set_source_files_properties(lib/so_util/so_util.c PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/source/kubridge_compat.h"
  )
endif()
add_executable(${CMAKE_PROJECT_NAME} ${SOURCES})

add_subdirectory(lib/libc_bridge)
add_dependencies(${CMAKE_PROJECT_NAME} SceLibcBridge)

if(NDK_PORT)
  add_subdirectory(lib/falso_ndk)
  add_dependencies(${CMAKE_PROJECT_NAME} FalsoNDK)
endif()

# Keep the hardware and Vita3K archives separate because their GXM ABI differs.
separate_arguments(VITAGL_MAKE_ARGS UNIX_COMMAND "${VITAGL_MAKE_FLAGS}")
find_program(VITAGL_MAKE NAMES gmake make REQUIRED)
set(VITAGL_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/lib/vitagl")
set(VITAGL_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/vitagl")
set(VITAGL_LIB "${VITAGL_BUILD_DIR}/libvitaGL.a")
file(COPY "${VITAGL_SOURCE_DIR}/source" "${VITAGL_SOURCE_DIR}/Makefile"
     DESTINATION "${VITAGL_BUILD_DIR}" PATTERN "*.o" EXCLUDE)

set(VITAGL_FLAGS_STAMP "${VITAGL_BUILD_DIR}/flags")
if(EXISTS "${VITAGL_FLAGS_STAMP}")
  file(READ "${VITAGL_FLAGS_STAMP}" VITAGL_OLD_FLAGS)
endif()
if(NOT VITAGL_OLD_FLAGS STREQUAL VITAGL_MAKE_FLAGS)
  file(GLOB_RECURSE VITAGL_OLD_OBJECTS "${VITAGL_BUILD_DIR}/source/*.o")
  file(REMOVE ${VITAGL_OLD_OBJECTS} "${VITAGL_LIB}")
  file(WRITE "${VITAGL_FLAGS_STAMP}" "${VITAGL_MAKE_FLAGS}")
endif()

include(ProcessorCount)
ProcessorCount(VITAGL_NPROC)
if(VITAGL_NPROC EQUAL 0)
  set(VITAGL_NPROC 4)
endif()
add_custom_target(vitaGL_build
  COMMAND "${VITAGL_MAKE}" -C "${VITAGL_BUILD_DIR}" -j${VITAGL_NPROC} ${VITAGL_MAKE_ARGS}
  BYPRODUCTS "${VITAGL_LIB}"
  COMMENT "Building vitaGL"
  VERBATIM
)
add_library(vitaGL STATIC IMPORTED)
set_target_properties(vitaGL PROPERTIES
  IMPORTED_LOCATION "${VITAGL_LIB}"
  INTERFACE_INCLUDE_DIRECTORIES "${VITAGL_SOURCE_DIR}/source"
)
add_dependencies(${CMAKE_PROJECT_NAME} vitaGL_build)

target_include_directories(${CMAKE_PROJECT_NAME} SYSTEM
                           PUBLIC ${CMAKE_SOURCE_DIR}/lib
                           )

target_include_directories(${CMAKE_PROJECT_NAME}
                           PUBLIC ${CMAKE_SOURCE_DIR}/source
                           )

if(NDK_PORT)
  target_link_libraries(${CMAKE_PROJECT_NAME}
                        FalsoNDK
                        )
endif()

target_link_libraries(${CMAKE_PROJECT_NAME}
                      -Wl,--whole-archive pthread -Wl,--no-whole-archive
                      SDL2_mixer
                      SDL2
                      modplug
                      opusfile
                      OpenSLES
                      sndfile
                      mp3lame
                      xmp-lite
                      SceNet_stub
                      curl mbedtls mbedx509 mbedcrypto zstd SceNetCtl_stub SceRtc_stub
                      mpg123
                      opus
                      vorbis
                      ogg
                      vorbisenc
                      vorbisfile
                      FLAC
                      stdc++
                      vitaGL
                      vitashark
                      SceShaccCgExt
                      taihen_stub
                      SceShaccCg_stub
                      z
                      m
                      ScePgf_stub
                      mathneon
                      ${CMAKE_BINARY_DIR}/lib/libc_bridge/stubs/libSceLibcBridge_stub.a
                      SceIme_stub
                      SceSysmodule_stub
                      SceNpTrophy_stub_weak
                      SceNpManager_stub_weak
                      SceRegistryMgr_stub
                      SceHid_stub
                      SceTouch_stub
                      SceMotion_stub
                      SceAppMgr_stub
                      SceRegistryMgr_stub
                      SceAppUtil_stub
                      SceAudio_stub
                      SceAudioIn_stub
                      SceCommonDialog_stub
                      SceDisplay_stub
                      SceKernelDmacMgr_stub
                      SceFios2_stub
                      SceCtrl_stub
                      SceSysmem_stub
                      SceGxm_stub
                      ScePower_stub
                      SceTouch_stub
                      SceVshBridge_stub
                      )

if(NOT GD1_COMPAT_RENDERER AND NOT VITA3K_TEST)
  target_link_libraries(${CMAKE_PROJECT_NAME} kubridge_stub)
endif()

# Reserve room for Vita module metadata before the writable ELF segment.
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE "-Wl,-T,${CMAKE_SOURCE_DIR}/vita-module-space.ld")

vita_create_self(eboot.bin ${CMAKE_PROJECT_NAME} UNSAFE NOASLR)
vita_create_vpk(${VITA_VPKNAME}.vpk ${VITA_TITLEID} eboot.bin
                VERSION ${VITA_VERSION}
                NAME ${VITA_APP_NAME}
                FILE ${CMAKE_SOURCE_DIR}/extras/cpuinfo cpuinfo
                ${CMAKE_SOURCE_DIR}/extras/github.pem github.pem
                ${CMAKE_SOURCE_DIR}/extras/TROPHY.TRP sce_sys/trophy/GDAS00001_00/TROPHY.TRP
                ${CMAKE_SOURCE_DIR}/extras/meminfo meminfo
                ${CMAKE_SOURCE_DIR}/extras/urandom urandom
                ${CMAKE_SOURCE_DIR}/extras/sce_sys/icon0.png sce_sys/icon0.png
                ${CMAKE_SOURCE_DIR}/extras/sce_sys/livearea/contents/bg0.png sce_sys/livearea/contents/bg0.png
                ${CMAKE_SOURCE_DIR}/extras/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
                ${CMAKE_SOURCE_DIR}/extras/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
                ${CMAKE_SOURCE_DIR}/extras/sce_sys/pic0.png sce_sys/pic0.png
                )

add_custom_target(send
                  COMMAND echo destroy | nc ${PSVITAIP} 1338
                  COMMAND echo destroy | nc ${PSVITAIP} 1338
                  COMMAND curl -T eboot.bin ftp://${PSVITAIP}:1337/ux0:/app/${VITA_TITLEID}/
                  COMMAND echo launch ${VITA_TITLEID} | nc ${PSVITAIP} 1338
                  DEPENDS ${VITA_VPKNAME}.vpk-vpk
                  )

add_custom_target(send_kvdb
                  COMMAND echo destroy | nc ${PSVITAIP} 1338
                  COMMAND curl -T eboot.bin ftp://${PSVITAIP}:1337/ux0:/app/${VITA_TITLEID}/
                  COMMAND echo launch ux0:/app/${VITA_TITLEID}/eboot.bin | nc ${PSVITAIP} 1338
                  DEPENDS ${VITA_VPKNAME}.vpk-vpk
                  )

add_custom_target(dump
                  COMMAND ${CMAKE_SOURCE_DIR}/extras/scripts/get_dump.sh ${PSVITAIP}
                  COMMAND python3 ${PARSECOREPATH} coredump ${CMAKE_PROJECT_NAME}
                  )

add_custom_target(reboot
                  COMMAND echo reboot | nc ${PSVITAIP} 1338
                  )
