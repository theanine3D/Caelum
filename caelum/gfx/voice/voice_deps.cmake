# Caelum voice chat libraries (pso_ep3_caelum_voice_chat.md), built from the checkouts in third_party/:
#   libdatachannel v0.24.6 (+ its submodules libjuice, usrsctp, plog)  MPL-2.0   peer connections, ICE, DTLS
#   Mbed TLS v3.6.8                                                     Apache-2.0 DTLS for libdatachannel
#   Opus v1.5.2                                                         BSD-3     voice codec
#   SpeexDSP 1.2.1                                                      BSD-3     noise suppression, gain, echo cancel
# All static; no programs, tests or install rules.
set(CAELUM_THIRD_PARTY "${CMAKE_CURRENT_LIST_DIR}/../../../third_party")
get_filename_component(CAELUM_THIRD_PARTY "${CAELUM_THIRD_PARTY}" ABSOLUTE)
foreach(dir libdatachannel mbedtls opus speexdsp)
  if(NOT EXISTS "${CAELUM_THIRD_PARTY}/${dir}")
    message(FATAL_ERROR "Voice chat needs third_party/${dir} (see pso_ep3_caelum_voice_chat.md, 'Third-party sources')")
  endif()
endforeach()

set(_caelum_shared ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CAELUM_THIRD_PARTY}/mbedtls" "${CMAKE_BINARY_DIR}/third_party/mbedtls" EXCLUDE_FROM_ALL)
# libdatachannel's DTLS code needs the DTLS-SRTP extension; the option changes Mbed TLS structures, so the library
# and everything that includes its headers must see it (PUBLIC user config file).
set(_mbed_cfg "${CMAKE_BINARY_DIR}/third_party/mbedtls_config")
file(WRITE "${_mbed_cfg}/caelum_mbedtls_config.h" "#define MBEDTLS_SSL_DTLS_SRTP\n")
foreach(t mbedcrypto mbedx509 mbedtls)
  target_include_directories(${t} PUBLIC "${_mbed_cfg}")
  target_compile_definitions(${t} PUBLIC "MBEDTLS_USER_CONFIG_FILE=\"caelum_mbedtls_config.h\"")
endforeach()
if(NOT TARGET MbedTLS::MbedTLS)
  add_library(MbedTLS::MbedTLS INTERFACE IMPORTED GLOBAL)
  target_link_libraries(MbedTLS::MbedTLS INTERFACE mbedtls mbedx509 mbedcrypto)
endif()

set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(NO_MEDIA ON CACHE BOOL "" FORCE)
set(NO_WEBSOCKET ON CACHE BOOL "" FORCE)
set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
add_subdirectory("${CAELUM_THIRD_PARTY}/libdatachannel" "${CMAKE_BINARY_DIR}/third_party/libdatachannel" EXCLUDE_FROM_ALL)

set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
if (MINGW)
  # MinGW: Opus's -fstack-protector-strong links libssp-0.dll, a GCC runtime DLL a player does not have (MSVC builds use
  # no stack protector here either)
  set(OPUS_STACK_PROTECTOR OFF CACHE BOOL "" FORCE)
  set(OPUS_FORTIFY_SOURCE OFF CACHE BOOL "" FORCE)   # also links ssp on MinGW
endif ()
add_subdirectory("${CAELUM_THIRD_PARTY}/opus" "${CMAKE_BINARY_DIR}/third_party/opus" EXCLUDE_FROM_ALL)

# SpeexDSP has no CMake build: its float build with the small FFT, and the config header autotools would write.
set(_speex "${CAELUM_THIRD_PARTY}/speexdsp")
file(WRITE "${CMAKE_BINARY_DIR}/third_party/speexdsp/include/speex/speexdsp_config_types.h"
"#ifndef SPEEXDSP_CONFIG_TYPES_H\n#define SPEEXDSP_CONFIG_TYPES_H\n#include <stdint.h>\n"
"typedef int16_t spx_int16_t;\ntypedef uint16_t spx_uint16_t;\ntypedef int32_t spx_int32_t;\ntypedef uint32_t spx_uint32_t;\n#endif\n")
add_library(caelum_speexdsp STATIC EXCLUDE_FROM_ALL
  ${_speex}/libspeexdsp/preprocess.c ${_speex}/libspeexdsp/filterbank.c ${_speex}/libspeexdsp/fftwrap.c
  ${_speex}/libspeexdsp/smallft.c ${_speex}/libspeexdsp/mdf.c ${_speex}/libspeexdsp/buffer.c ${_speex}/libspeexdsp/resample.c)
target_include_directories(caelum_speexdsp PUBLIC "${CMAKE_BINARY_DIR}/third_party/speexdsp/include"
  "${CMAKE_BINARY_DIR}/third_party/speexdsp/include/speex" "${_speex}/include")   # speexdsp_types.h: #include "speexdsp_config_types.h"
target_compile_definitions(caelum_speexdsp PRIVATE FLOATING_POINT USE_SMALLFT EXPORT=)
if(MSVC)
  target_compile_options(caelum_speexdsp PRIVATE /wd4244 /wd4305 /wd4267)
endif()

set(BUILD_SHARED_LIBS ${_caelum_shared})

# The engine: core logic + devices/connections, linked into pso_gfx and the checks.
add_library(caelum_voice STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/voice_core.cpp" "${CMAKE_CURRENT_LIST_DIR}/voice_session.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/voice_echo.cpp")
target_include_directories(caelum_voice PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(caelum_voice PUBLIC datachannel-static opus caelum_speexdsp)
target_compile_features(caelum_voice PUBLIC cxx_std_20)

# The device engine (SDL3 audio, SpeexDSP) used by pso_gfx and every check that compiles pso_gfx.c.
# Only where SDL3 exists (the Aurora tree); the standalone checks (tools/voice_check) build without it.
if(TARGET SDL3::SDL3)
  add_library(caelum_voice_engine STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/voice_engine.cpp")
  target_link_libraries(caelum_voice_engine PUBLIC caelum_voice caelum_speexdsp SDL3::SDL3)
endif()
