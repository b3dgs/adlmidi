# Builds the MIDI decoder library: the synthesizer, the MIDI sequencer, the embedded banks without the grey-zone
# ones and three OPL3 emulators of libADLMIDI (third_party/libadlmidi), the decoder API
# (native/include/adlmidi_decoder.h) and, unless ADLMIDI_JNI is OFF, its JNI binding for com.b3dgs.adlmidi.AdlMidi.
#
# Outputs one shared library: libadlmidi.so (Linux, Android), libadlmidi.dylib (macOS), adlmidi.dll (Windows). Its
# only dependencies are the C library and the math library: the C++ runtime is linked statically on Linux, Windows
# and Android (macOS uses its system libc++).

cmake_minimum_required(VERSION 3.16)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libadlmidi/REVISION" ADLMIDI_REVISION)
string(STRIP "${ADLMIDI_REVISION}" ADLMIDI_REVISION)
string(REGEX REPLACE " .*" "" ADLMIDI_TAG "${ADLMIDI_REVISION}")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" ADLMIDI_DECODER_VERSION)
string(STRIP "${ADLMIDI_DECODER_VERSION}" ADLMIDI_DECODER_VERSION)

project(adlmidi VERSION ${ADLMIDI_DECODER_VERSION} LANGUAGES C CXX)

option(ADLMIDI_JNI "Build the JNI binding of com.b3dgs.adlmidi.AdlMidi" ON)
option(ADLMIDI_TESTS "Build the native tests" ON)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Sources of libADLMIDI (copied unchanged by scripts/import-libadlmidi.sh)
# ---------------------------------------------------------------------------------------------------------------------

set(ADLMIDI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libadlmidi")

# The synthesizer, the sequencer, the WOPL reader, the OPL models and the embedded banks without the grey-zone ones.
set(ADLMIDI_CORE_SOURCES
  src/adlmidi.cpp src/adlmidi_load.cpp src/adlmidi_midiplay.cpp src/adlmidi_opl3.cpp src/adlmidi_private.cpp
  src/adlmidi_sequencer.cpp src/inst_db_no_grey.cpp src/wopl/wopl_file.c
  src/models/model_ail.c src/models/model_apogee.c src/models/model_dmx.c src/models/model_generic.c
  src/models/model_hmi_sos.c src/models/model_msadlib.c src/models/model_oconnell.c src/models/model_win9x.c)
# The emulators: Nuked OPL3 (its switch also brings Nuked OPL3 Fast, Nuked OPL2 Lite and Nuked CQM), DOSBox and Opal.
set(ADLMIDI_CHIP_SOURCES
  src/chips/nuked_opl3.cpp src/chips/nuked/nukedopl3.c src/chips/nuked_opl3_fast.cpp
  src/chips/nuked_fast/nukedopl3_fast.c src/chips/nuked_opl2.cpp src/chips/nuked/nukedopl2.c src/chips/nuked_cqm.cpp
  src/chips/nuked_cqm/cqm.c src/chips/dosbox_opl3.cpp src/chips/dosbox_opl2.cpp src/chips/dosbox/dbopl.cpp
  src/chips/opal_opl3.cpp src/chips/opal/opal.c)
set(ADLMIDI_SOURCES)
foreach(f ${ADLMIDI_CORE_SOURCES} ${ADLMIDI_CHIP_SOURCES})
  list(APPEND ADLMIDI_SOURCES "${ADLMIDI_DIR}/${f}")
endforeach()

# The emulators left out of this selection. The upstream build also defines ENABLE_END_SILENCE_SKIPPING, which drops
# the delay before an End of Track event on its own row: left out, a song lasts up to its end event, so that a game
# that loops it keeps its rhythm.
set(ADLMIDI_DEFINITIONS
  ADLMIDI_DISABLE_JAVA_EMULATOR ADLMIDI_DISABLE_ESFMU_EMULATOR ADLMIDI_DISABLE_MAME_OPL2_EMULATOR
  ADLMIDI_DISABLE_YMFM_EMULATOR)

# One object library for the sources of libADLMIDI, compiled as its own build does. Their warnings are theirs: the
# sources stay unchanged, so they are not compiled with the warnings of the decoder.
add_library(adlmidi_core OBJECT ${ADLMIDI_SOURCES})
target_include_directories(adlmidi_core PRIVATE "${ADLMIDI_DIR}/include" "${ADLMIDI_DIR}/src")
target_compile_definitions(adlmidi_core PRIVATE ${ADLMIDI_DEFINITIONS} ADLMIDI_BUILD)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(adlmidi_core PRIVATE -w)
endif()
if(MSVC)
  target_compile_definitions(adlmidi_core PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Decoder
# ---------------------------------------------------------------------------------------------------------------------

set(DECODER_SOURCES native/src/adlmidi_decoder.cpp native/src/adlmidi_formats.cpp)

function(adlmidi_decoder_options target)
  target_compile_definitions(${target} PRIVATE
    ${ADLMIDI_DEFINITIONS}
    ADLMIDI_DECODER_VERSION="${ADLMIDI_DECODER_VERSION}"
    ADLMIDI_REVISION_TEXT="libADLMIDI ${ADLMIDI_TAG}")
  target_include_directories(${target} PUBLIC native/include)
  target_include_directories(${target} PRIVATE native/src)
  # The header of libADLMIDI is theirs: no warning of the decoder for it.
  target_include_directories(${target} SYSTEM PRIVATE "${ADLMIDI_DIR}/include")
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

find_package(Threads REQUIRED)
set(ADLMIDI_SYSTEM_LIBS Threads::Threads)
if(NOT WIN32 AND NOT APPLE)
  list(APPEND ADLMIDI_SYSTEM_LIBS m)
endif()

# Static library for the native tests and for C users.
add_library(adlmidi_decoder_static STATIC ${DECODER_SOURCES} $<TARGET_OBJECTS:adlmidi_core>)
adlmidi_decoder_options(adlmidi_decoder_static)
target_link_libraries(adlmidi_decoder_static PUBLIC ${ADLMIDI_SYSTEM_LIBS})

# Shared library: the decoder and, with ADLMIDI_JNI, its JNI binding.
set(SHARED_SOURCES ${DECODER_SOURCES})
if(ADLMIDI_JNI)
  list(APPEND SHARED_SOURCES native/src/adlmidi_jni.c)
endif()
add_library(adlmidi SHARED ${SHARED_SOURCES} $<TARGET_OBJECTS:adlmidi_core>)
adlmidi_decoder_options(adlmidi)
target_link_libraries(adlmidi PRIVATE ${ADLMIDI_SYSTEM_LIBS})
if(WIN32)
  # adlmidi.dll, without the lib prefix of MinGW, and without a dependency on the MinGW runtime DLLs.
  set_target_properties(adlmidi PROPERTIES PREFIX "")
  target_link_options(adlmidi PRIVATE -static-libgcc -static-libstdc++ -static)
  if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    # 32-bit: the JNI functions are __stdcall, which MinGW exports as Java_..._nativeOpen@24, a name the JVM does
    # not look for (it tries Java_..._nativeOpen and _Java_..._nativeOpen@24). Exported without the @ suffix.
    target_link_options(adlmidi PRIVATE "-Wl,--kill-at")
  endif()
elseif(ANDROID)
  # The C++ runtime is linked statically by ANDROID_STL=c++_static (the default of the NDK toolchain).
  # 16 KB pages, required by Android 15 and later on 64-bit devices.
  target_link_options(adlmidi PRIVATE "-Wl,-z,max-page-size=16384" "-Wl,--exclude-libs,ALL")
elseif(NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU")
  # No dependency on the libstdc++ of the system: the library runs on any glibc 2.28 or later.
  # The symbols of the static runtime stay hidden.
  target_link_options(adlmidi PRIVATE -static-libstdc++ -static-libgcc "-Wl,--exclude-libs,ALL")
endif()
if(NOT WIN32 AND NOT APPLE)
  # Only the decoder API and the JNI functions are exported.
  target_link_options(adlmidi PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/native/exports.map")
  set_target_properties(adlmidi PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/native/exports.map")
endif()
if(NOT APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  # No symbol table in release builds: only the exported functions stay visible.
  target_link_options(adlmidi PRIVATE $<$<CONFIG:Release>:-s>)
endif()

if(ADLMIDI_JNI)
  if(ANDROID)
    # jni.h is part of the NDK sysroot.
  else()
    find_package(JNI REQUIRED COMPONENTS JVM)
    target_include_directories(adlmidi PRIVATE ${JNI_INCLUDE_DIRS})
  endif()
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------------------------------------------------

# A cross build runs the test through the emulator of its toolchain file (CMAKE_CROSSCOMPILING_EMULATOR), if any.
if(ADLMIDI_TESTS AND (NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR))
  enable_testing()
  add_executable(adlmidi_decoder_test native/test/adlmidi_decoder_test.c)
  target_link_libraries(adlmidi_decoder_test PRIVATE adlmidi_decoder_static)
  set_target_properties(adlmidi_decoder_test PROPERTIES LINKER_LANGUAGE CXX)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(adlmidi_decoder_test PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME adlmidi_decoder_test
           COMMAND adlmidi_decoder_test "${CMAKE_CURRENT_SOURCE_DIR}/src/test/resources/com/b3dgs/adlmidi")
endif()
