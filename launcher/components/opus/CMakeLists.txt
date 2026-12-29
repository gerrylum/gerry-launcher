# Opus 1.5.2, the sound format of the voice server (https://opus-codec.org, BSD license). Whole numbers only, without
# the neural parts. The source is a git submodule.
set(O "${CMAKE_CURRENT_LIST_DIR}/opus")
if(NOT EXISTS "${O}/include/opus.h")
    message(FATAL_ERROR "The source of Opus is missing. Get it with: git submodule update --init")
endif()
file(GLOB src "${O}/celt/*.c" "${O}/silk/*.c" "${O}/silk/fixed/*.c")
list(REMOVE_ITEM src "${O}/celt/opus_custom_demo.c")
list(APPEND src "${O}/src/opus.c" "${O}/src/opus_decoder.c" "${O}/src/opus_encoder.c" "${O}/src/extensions.c" "${O}/src/repacketizer.c")
idf_component_register(SRCS ${src} INCLUDE_DIRS "opus/include" PRIV_INCLUDE_DIRS "opus" "opus/celt" "opus/silk" "opus/silk/fixed")
target_compile_definitions(${COMPONENT_LIB} PRIVATE OPUS_BUILD FIXED_POINT DISABLE_FLOAT_API VAR_ARRAYS PACKAGE_VERSION="1.5.2")
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -w)
