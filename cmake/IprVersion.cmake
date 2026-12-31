# Writes the version header of the application at each build: the release label given to a
# published build (IPR_RELEASE_LABEL), or else the Git description of the sources, such as
# 0.9.180-beta-14-g1f02ff1, with -modified when tracked files differ from that commit.
# The header is rewritten only when the version changes, so that nothing recompiles for nothing.
# Run with: cmake -DLABEL=<label or empty> -DGIT=<git> -DSOURCE_DIR=<dir> -DOUTPUT=<header> -P IprVersion.cmake

if(NOT LABEL STREQUAL "")
    set(version "${LABEL}")
else()
    set(version "dev")
    if(GIT)
        execute_process(
            COMMAND "${GIT}" describe --tags --match "v[0-9]*" --dirty=-modified
            WORKING_DIRECTORY "${SOURCE_DIR}"
            OUTPUT_VARIABLE described
            RESULT_VARIABLE failed
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        if(NOT failed AND NOT described STREQUAL "")
            string(REGEX REPLACE "^v" "" version "${described}")
        endif()
    endif()
endif()

# The commit of the sources, for the log (#97): unknown outside a Git checkout.
set(commit "unknown")
if(GIT)
    execute_process(
        COMMAND "${GIT}" rev-parse --short=12 HEAD
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE head
        RESULT_VARIABLE failed
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(NOT failed AND NOT head STREQUAL "")
        set(commit "${head}")
    endif()
endif()

set(content "#ifndef IPR_GENERATED_IPRVERSION_H
#define IPR_GENERATED_IPRVERSION_H

// Written by cmake/IprVersion.cmake at each build.
#define IPR_VERSION_LABEL \"${version}\"
#define IPR_SOURCE_COMMIT \"${commit}\"

#endif // IPR_GENERATED_IPRVERSION_H
")
set(current "")
if(EXISTS "${OUTPUT}")
    file(READ "${OUTPUT}" current)
endif()
if(NOT current STREQUAL content)
    file(WRITE "${OUTPUT}" "${content}")
endif()
