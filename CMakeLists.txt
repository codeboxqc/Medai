cmake_minimum_required(VERSION 3.21)
project(MedAI VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Portable RPATH on Linux/BSD and macOS so bundled .so / .dylib load directly next to the executable
if(APPLE)
    set(CMAKE_BUILD_RPATH "@executable_path;@executable_path/lib")
    set(CMAKE_INSTALL_RPATH "@executable_path;@executable_path/lib")
elseif(UNIX AND NOT WIN32)
    set(CMAKE_BUILD_RPATH "$ORIGIN;$ORIGIN/lib;$ORIGIN/bin")
    set(CMAKE_INSTALL_RPATH "$ORIGIN;$ORIGIN/lib;$ORIGIN/bin")
endif()

# Optional in-memory inference backends (NO CLI subprocesses)
set(MEDAI_LIBINFER_DIR "" CACHE PATH "Path to local codeboxqc/libinfer repository or install prefix")
set(MEDAI_LLAMACPP_DIR "" CACHE PATH "Optional path to local llama.cpp source or build prefix")

# Auto-detect sibling ../libinfer if present and MEDAI_LIBINFER_DIR was not explicitly provided
if(NOT MEDAI_LIBINFER_DIR AND NOT MEDAI_LLAMACPP_DIR)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../libinfer/CMakeLists.txt")
        get_filename_component(_AUTO_LIBINFER "${CMAKE_CURRENT_SOURCE_DIR}/../libinfer" ABSOLUTE)
        set(MEDAI_LIBINFER_DIR "${_AUTO_LIBINFER}" CACHE PATH "Auto-detected sibling codeboxqc/libinfer" FORCE)
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/libinfer/CMakeLists.txt")
        get_filename_component(_AUTO_LIBINFER "${CMAKE_CURRENT_SOURCE_DIR}/external/libinfer" ABSOLUTE)
        set(MEDAI_LIBINFER_DIR "${_AUTO_LIBINFER}" CACHE PATH "Auto-detected external/libinfer" FORCE)
    endif()
endif()

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)

set(MEDAI_SOURCES
    src/main.cpp
    src/core/App.cpp
    src/core/Theme.cpp
    src/core/Settings.cpp
    src/core/SystemMonitor.cpp
    src/ai/GgufInspector.cpp
    src/ai/LibInferBridge.cpp
    src/ai/ModelManager.cpp
    src/ui/DrawPrimitives.cpp
    src/ui/SystemFont.cpp
    src/ui/DoctorAvatar.cpp
    src/ui/ChatWidget.cpp
    src/ui/TextComposer.cpp
    src/ui/Dropdown.cpp
)

if(WIN32)
    add_executable(MedAI WIN32 ${MEDAI_SOURCES} src/medai.rc)
else()
    add_executable(MedAI ${MEDAI_SOURCES})
endif()

target_include_directories(MedAI PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(MedAI PRIVATE
    SDL3::SDL3
    SDL3_ttf::SDL3_ttf
)

if(MSVC)
    target_compile_options(MedAI PRIVATE /utf-8 /W3 /O2)
else()
    target_compile_options(MedAI PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Platform system libraries (process RAM telemetry & Linux system font discovery)
if(WIN32)
    target_link_libraries(MedAI PRIVATE psapi shell32)
    target_compile_definitions(MedAI PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
elseif(APPLE)
    find_library(COREFOUNDATION_FRAMEWORK CoreFoundation)
    if(COREFOUNDATION_FRAMEWORK)
        target_link_libraries(MedAI PRIVATE ${COREFOUNDATION_FRAMEWORK})
    endif()
elseif(UNIX)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(FONTCONFIG QUIET fontconfig)
        if(FONTCONFIG_FOUND)
            target_compile_definitions(MedAI PRIVATE MEDAI_HAS_FONTCONFIG=1)
            target_include_directories(MedAI PRIVATE ${FONTCONFIG_INCLUDE_DIRS})
            target_link_libraries(MedAI PRIVATE ${FONTCONFIG_LIBRARIES})
        endif()
    endif()
    find_package(Threads REQUIRED)
    target_link_libraries(MedAI PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()

# Hook for github.com/codeboxqc/libinfer
if(MEDAI_LIBINFER_DIR AND EXISTS "${MEDAI_LIBINFER_DIR}")
    message(STATUS "MedAI: Configuring codeboxqc/libinfer from ${MEDAI_LIBINFER_DIR}")
    target_compile_definitions(MedAI PRIVATE MEDAI_HAS_LIBINFER=1)
    if(EXISTS "${MEDAI_LIBINFER_DIR}/CMakeLists.txt")
        set(INFER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(INFER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        add_subdirectory("${MEDAI_LIBINFER_DIR}" "${CMAKE_BINARY_DIR}/libinfer_build")
        if(TARGET libinfer)
            target_link_libraries(MedAI PRIVATE libinfer)
        elseif(TARGET infer_core)
            target_link_libraries(MedAI PRIVATE infer_core)
        elseif(TARGET infer)
            target_link_libraries(MedAI PRIVATE infer)
        endif()
    else()
        find_library(LIBINFER_LIB NAMES infer infer_core libinfer PATHS "${MEDAI_LIBINFER_DIR}/lib" "${MEDAI_LIBINFER_DIR}/bin" "${MEDAI_LIBINFER_DIR}")
        if(LIBINFER_LIB)
            target_link_libraries(MedAI PRIVATE "${LIBINFER_LIB}")
        endif()
    endif()
    if(EXISTS "${MEDAI_LIBINFER_DIR}/include")
        target_include_directories(MedAI PRIVATE "${MEDAI_LIBINFER_DIR}/include")
    else()
        target_include_directories(MedAI PRIVATE "${MEDAI_LIBINFER_DIR}")
    endif()
elseif(MEDAI_LLAMACPP_DIR AND EXISTS "${MEDAI_LLAMACPP_DIR}")
    message(STATUS "MedAI: Configuring in-memory llama.cpp from ${MEDAI_LLAMACPP_DIR}")
    target_compile_definitions(MedAI PRIVATE MEDAI_HAS_LLAMACPP=1)
    if(EXISTS "${MEDAI_LLAMACPP_DIR}/CMakeLists.txt")
        set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)
        set(LLAMA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
        add_subdirectory("${MEDAI_LLAMACPP_DIR}" "${CMAKE_BINARY_DIR}/llama_build")
        target_link_libraries(MedAI PRIVATE llama ggml)
    else()
        find_package(llama CONFIG REQUIRED PATHS "${MEDAI_LLAMACPP_DIR}")
        target_link_libraries(MedAI PRIVATE llama)
    endif()
else()
    message(STATUS "MedAI: Building UI + GGUF inspector standalone (set -DMEDAI_LIBINFER_DIR=... or -DMEDAI_LLAMACPP_DIR=... to enable inference)")
endif()

# On Windows, automatically copy imported runtime DLLs (SDL3.dll, SDL3_ttf.dll, infer_core.dll, etc.)
if(WIN32)
    add_custom_command(TARGET MedAI POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:MedAI>
            "$<TARGET_FILE_DIR:MedAI>"
        COMMAND_EXPAND_LISTS
    )
endif()

# Bundle built shared libraries (.dll / .so / .dylib), SDL3, config/settings.json, and models/ next to MedAI
set(_MEDAI_SDL_SONAME_ARGS "")
if(NOT WIN32)
    list(APPEND _MEDAI_SDL_SONAME_ARGS
        "-DSDL3_SONAME=$<TARGET_SONAME_FILE:SDL3::SDL3>"
        "-DSDL3_TTF_SONAME=$<TARGET_SONAME_FILE:SDL3_ttf::SDL3_ttf>"
    )
endif()

add_custom_command(TARGET MedAI POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        "-DTARGET_DIR=$<TARGET_FILE_DIR:MedAI>"
        "-DBINARY_DIR=${CMAKE_BINARY_DIR}"
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DSDL3_LIB=$<TARGET_FILE:SDL3::SDL3>"
        "-DSDL3_TTF_LIB=$<TARGET_FILE:SDL3_ttf::SDL3_ttf>"
        ${_MEDAI_SDL_SONAME_ARGS}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleRuntime.cmake"
    COMMAND_EXPAND_LISTS
)

# Portable install rule (cmake --install build --prefix dist)
install(TARGETS MedAI RUNTIME DESTINATION .)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/config/" DESTINATION config FILES_MATCHING PATTERN "*.json")
install(DIRECTORY DESTINATION models)
install(CODE "
    execute_process(COMMAND \"${CMAKE_COMMAND}\"
        \"-DTARGET_DIR=\${CMAKE_INSTALL_PREFIX}\"
        \"-DBINARY_DIR=${CMAKE_BINARY_DIR}\"
        \"-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}\"
        -P \"${CMAKE_CURRENT_SOURCE_DIR}/cmake/BundleRuntime.cmake\"
    )
")
