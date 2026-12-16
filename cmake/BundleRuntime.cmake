# Cross-platform post-build runtime bundler for MedAI
# Ensures all built shared libraries (DLL / .so / .dylib), config/settings.json,
# and models/ directory sit directly alongside the compiled executable.

if(NOT DEFINED TARGET_DIR OR NOT DEFINED BINARY_DIR OR NOT DEFINED SOURCE_DIR)
    message(FATAL_ERROR "BundleRuntime.cmake requires TARGET_DIR, BINARY_DIR, and SOURCE_DIR")
endif()

if(NOT EXISTS "${TARGET_DIR}/models")
    file(MAKE_DIRECTORY "${TARGET_DIR}/models")
endif()
file(MAKE_DIRECTORY "${TARGET_DIR}/config")

if(NOT EXISTS "${TARGET_DIR}/config/settings.json")
    file(COPY_FILE
        "${SOURCE_DIR}/config/settings.json"
        "${TARGET_DIR}/config/settings.json"
        ONLY_IF_DIFFERENT
    )
endif()

# Gather candidate shared libraries generated in the build tree (libinfer, llama, ggml backends)
file(GLOB_RECURSE BUILT_SHARED_LIBS
    FOLLOW_SYMLINKS
    "${BINARY_DIR}/bin/*.dll"
    "${BINARY_DIR}/bin/Release/*.dll"
    "${BINARY_DIR}/libinfer_build/*.dll"
    "${BINARY_DIR}/llama_build/*.dll"
    "${BINARY_DIR}/bin/libggml*.so*"
    "${BINARY_DIR}/bin/libllama*.so*"
    "${BINARY_DIR}/bin/libinfer*.so*"
    "${BINARY_DIR}/libSDL3*.so*"
    "${BINARY_DIR}/libSDL3*.dylib"
    "${BINARY_DIR}/SDL3*.dll"
    "${BINARY_DIR}/libinfer_build/libinfer*.so*"
    "${BINARY_DIR}/libinfer_build/libllama*.so*"
    "${BINARY_DIR}/libinfer_build/libggml*.so*"
    "${BINARY_DIR}/llama_build/libllama*.so*"
    "${BINARY_DIR}/llama_build/libggml*.so*"
    "${BINARY_DIR}/bin/libggml*.dylib"
    "${BINARY_DIR}/bin/libllama*.dylib"
    "${BINARY_DIR}/bin/libinfer*.dylib"
    "${BINARY_DIR}/libinfer_build/libinfer*.dylib"
    "${BINARY_DIR}/libinfer_build/libllama*.dylib"
    "${BINARY_DIR}/libinfer_build/libggml*.dylib"
    "${BINARY_DIR}/llama_build/libllama*.dylib"
    "${BINARY_DIR}/llama_build/libggml*.dylib"
)

foreach(LIB_FILE IN LISTS BUILT_SHARED_LIBS)
    get_filename_component(LIB_DIR "${LIB_FILE}" DIRECTORY)
    if(NOT "${LIB_DIR}" STREQUAL "${TARGET_DIR}")
        file(COPY "${LIB_FILE}" DESTINATION "${TARGET_DIR}")
    endif()
endforeach()

# Also bundle SDL3 and SDL3_ttf shared libraries (+ SONAME symlinks) when passed
foreach(EXTRA_VAR SDL3_LIB SDL3_SONAME SDL3_TTF_LIB SDL3_TTF_SONAME)
    if(DEFINED ${EXTRA_VAR} AND EXISTS "${${EXTRA_VAR}}")
        get_filename_component(_EXT "${${EXTRA_VAR}}" EXT)
        if(_EXT MATCHES "\\.(dll|so|dylib)" OR "${${EXTRA_VAR}}" MATCHES "\\.so\\.")
            get_filename_component(_EDIR "${${EXTRA_VAR}}" DIRECTORY)
            if(NOT "${_EDIR}" STREQUAL "${TARGET_DIR}")
                file(COPY "${${EXTRA_VAR}}" DESTINATION "${TARGET_DIR}" FOLLOW_SYMLINK_CHAIN)
            endif()
        endif()
    endif()
endforeach()
