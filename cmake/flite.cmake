# Builds Flite with one American voice (cmu_us_slt) as a static library.
# Source lists as in its own Makefiles, without what plays sound.
enable_language(C)
set(FLITE ${CMAKE_SOURCE_DIR}/third_party/flite)
file(GLOB FLITE_SOURCES
    ${FLITE}/src/cg/*.c ${FLITE}/src/hrg/*.c ${FLITE}/src/lexicon/*.c ${FLITE}/src/regex/*.c
    ${FLITE}/src/speech/*.c ${FLITE}/src/stats/*.c ${FLITE}/src/synth/*.c ${FLITE}/src/utils/*.c
    ${FLITE}/src/wavesynth/*.c ${FLITE}/lang/usenglish/*.c ${FLITE}/lang/cmu_us_slt/*.c)
list(FILTER FLITE_SOURCES EXCLUDE REGEX "cst_(mmap_(none|win32)|file_(palmos|wince))\\.c$")
foreach(f cmu_lts_rules cmu_lts_model cmu_lex cmu_lex_entries cmu_lex_data cmu_postlex)
    list(APPEND FLITE_SOURCES ${FLITE}/lang/cmulex/${f}.c)
endforeach()
add_library(coachman-flite STATIC ${FLITE_SOURCES} ${CMAKE_SOURCE_DIR}/voice/flite_no_audio.c)
target_include_directories(coachman-flite PUBLIC ${FLITE}/include
    PRIVATE ${FLITE}/lang/usenglish ${FLITE}/lang/cmulex ${FLITE}/src/audio)
target_compile_definitions(coachman-flite PRIVATE CST_AUDIO_NONE)
# Its warnings are not ours to fix.
target_compile_options(coachman-flite PRIVATE -O2 -w -fno-sanitize=all)
target_link_libraries(coachman-flite PUBLIC m)
set_target_properties(coachman-flite PROPERTIES POSITION_INDEPENDENT_CODE ON)
