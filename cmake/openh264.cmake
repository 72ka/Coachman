# Builds OpenH264's encoder (not its decoder) as a static library.
# Source lists as in its codec/{encoder,common,processing}/targets.mk.
set(H264 ${CMAKE_SOURCE_DIR}/third_party/openh264/codec)
file(GLOB H264_SOURCES
    ${H264}/encoder/core/src/*.cpp ${H264}/encoder/plus/src/*.cpp
    ${H264}/common/src/*.cpp ${H264}/processing/src/*/*.cpp)
list(FILTER H264_SOURCES EXCLUDE REGEX "DllEntry")
set(H264_ASM)
# Ask the compiler, not CMAKE_SYSTEM_PROCESSOR: SDK builds may report the build machine.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("#ifndef __aarch64__\n#error\n#endif\nint main(){}" H264_IS_ARM64)
check_cxx_source_compiles("#ifndef __arm__\n#error\n#endif\nint main(){}" H264_IS_ARM32)
if(H264_IS_ARM64)
    set(H264_ARM arm64)
    set(H264_DEFINE HAVE_NEON_AARCH64)
elseif(H264_IS_ARM32)
    set(H264_ARM arm)
    set(H264_DEFINE HAVE_NEON)
endif()
if(H264_ARM)
    enable_language(ASM)
    file(GLOB H264_ASM ${H264}/encoder/core/${H264_ARM}/*.S ${H264}/common/${H264_ARM}/*.S
         ${H264}/processing/src/${H264_ARM}/*.S)
endif()
add_library(coachman-openh264 STATIC ${H264_SOURCES} ${H264_ASM})
target_include_directories(coachman-openh264
    PUBLIC ${H264}/api/wels
    PRIVATE ${H264}/common/inc ${H264}/encoder/core/inc ${H264}/encoder/plus/inc
            ${H264}/processing/interface ${H264}/processing/src/common
            ${H264}/processing/src/adaptivequantization ${H264}/processing/src/downsample
            ${H264}/processing/src/scrolldetection ${H264}/processing/src/vaacalc)
if(H264_ARM)
    target_include_directories(coachman-openh264 PRIVATE ${H264}/common/${H264_ARM})
    target_compile_definitions(coachman-openh264 PRIVATE ${H264_DEFINE})
    if(H264_ARM STREQUAL arm)
        set_source_files_properties(${H264_ASM} PROPERTIES COMPILE_FLAGS "-march=armv7-a -mfpu=neon")
    endif()
endif()
# Real-time encoding needs optimisation even in debug builds; its warnings are not ours to fix.
target_compile_options(coachman-openh264 PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-O3> -w -fno-sanitize=all)
target_link_libraries(coachman-openh264 PUBLIC Threads::Threads)
set_target_properties(coachman-openh264 PROPERTIES POSITION_INDEPENDENT_CODE ON)
