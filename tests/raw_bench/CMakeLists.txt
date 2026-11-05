cmake_minimum_required(VERSION 3.21)
project(IPRRawBench LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core)
find_path(LIBRAW_INCLUDE_DIR libraw/libraw.h REQUIRED)
find_library(LIBRAW_LIBRARY NAMES raw libraw PATH_SUFFIXES manual-link REQUIRED)
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE IPR_BENCH_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
add_executable(iprRawUnpackCapture unpack_capture.cpp)
target_include_directories(iprRawUnpackCapture PRIVATE "${LIBRAW_INCLUDE_DIR}")
target_link_libraries(iprRawUnpackCapture PRIVATE Qt6::Core "${LIBRAW_LIBRARY}")
target_compile_definitions(iprRawUnpackCapture PRIVATE IPR_BENCH_REVISION="${IPR_BENCH_REVISION}")
include(CTest)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME rawBenchCaptureContract COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${CMAKE_CURRENT_SOURCE_DIR}" -p test_capture.py)
add_test(NAME rawBenchProductionContract COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${CMAKE_CURRENT_SOURCE_DIR}" -p test_production_campaign.py)
add_test(NAME rawBenchSignedMeasurement COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${CMAKE_CURRENT_SOURCE_DIR}" -p "test_signed*.py")
add_test(NAME rawBenchFloatInlet COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${CMAKE_CURRENT_SOURCE_DIR}" -p test_float_qualification.py)
add_test(NAME rawBenchSignalSurvey COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${CMAKE_CURRENT_SOURCE_DIR}" -p test_signal_noise_survey.py)
add_test(NAME rawBenchSignalDenoiseReference COMMAND "${Python3_EXECUTABLE}" -m unittest discover
    -s "${CMAKE_CURRENT_SOURCE_DIR}" -p test_signal_denoise.py)

# C2 module bench: compile the committed development sources in this worktree,
# never link an engine or CMake cache from another agent's build.
find_package(OpenCV REQUIRED COMPONENTS core imgproc)
find_package(Threads REQUIRED)
get_filename_component(IPR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_executable(cameraDenoiseTests test_camera_denoise.cpp "${IPR_ROOT}/src/raw/CameraDenoise.cpp")
target_include_directories(cameraDenoiseTests PRIVATE "${IPR_ROOT}/src/raw" ${OpenCV_INCLUDE_DIRS})
target_link_libraries(cameraDenoiseTests PRIVATE ${OpenCV_LIBS} Threads::Threads)
if(WIN32)
    target_link_libraries(cameraDenoiseTests PRIVATE Psapi)
endif()
add_test(NAME cameraDenoiseContract COMMAND cameraDenoiseTests)
set_tests_properties(cameraDenoiseContract PROPERTIES TIMEOUT 120)
set(IPR_RAW_SOURCE_ROOT "${IPR_ROOT}" CACHE PATH "Frozen engine source for module capture")
set(IPR_RAW_ENGINE_REVISION "" CACHE STRING "Explicit revision of an archived engine; empty uses worktree HEAD")
if(NOT IPR_RAW_ENGINE_REVISION)
    if(NOT IPR_RAW_SOURCE_ROOT STREQUAL IPR_ROOT)
        message(FATAL_ERROR "An archived engine needs an explicit IPR_RAW_ENGINE_REVISION")
    endif()
    set(IPR_RAW_ENGINE_REVISION "${IPR_BENCH_REVISION}")
endif()
add_executable(iprRawDevelopmentCapture development_capture.cpp
    "${IPR_RAW_SOURCE_ROOT}/src/raw/RawInput.cpp" "${IPR_RAW_SOURCE_ROOT}/src/raw/LibRawInput.cpp"
    "${IPR_RAW_SOURCE_ROOT}/src/raw/RawDevelopment.cpp" "${IPR_RAW_SOURCE_ROOT}/src/raw/Demosaic.cpp")
target_include_directories(iprRawDevelopmentCapture PRIVATE "${IPR_RAW_SOURCE_ROOT}/src/raw" "${LIBRAW_INCLUDE_DIR}" ${OpenCV_INCLUDE_DIRS})
target_link_libraries(iprRawDevelopmentCapture PRIVATE Qt6::Core "${LIBRAW_LIBRARY}" ${OpenCV_LIBS})
target_compile_definitions(iprRawDevelopmentCapture PRIVATE IPR_WITH_LIBRAW=1
    IPR_BENCH_REVISION="${IPR_BENCH_REVISION}" IPR_RAW_ENGINE_REVISION="${IPR_RAW_ENGINE_REVISION}")

# The classical comparator of the neural study: production's RCD and intensity denoising only.
set(IPR_CFA_PATH_SOURCES "${IPR_ROOT}/src/raw/Demosaic.cpp" "${IPR_ROOT}/src/raw/CameraDenoise.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${IPR_CFA_PATH_SOURCES})
file(SHA256 "${IPR_ROOT}/src/raw/Demosaic.cpp" IPR_DEMOSAIC_SHA256)
file(SHA256 "${IPR_ROOT}/src/raw/CameraDenoise.cpp" IPR_CAMERA_DENOISE_SHA256)
add_executable(iprCfaPathBench cfa_path_bench.cpp ${IPR_CFA_PATH_SOURCES})
target_include_directories(iprCfaPathBench PRIVATE "${IPR_ROOT}/src/raw" ${OpenCV_INCLUDE_DIRS})
target_link_libraries(iprCfaPathBench PRIVATE Qt6::Core ${OpenCV_LIBS} Threads::Threads)
target_compile_definitions(iprCfaPathBench PRIVATE IPR_BENCH_REVISION="${IPR_BENCH_REVISION}"
    IPR_DEMOSAIC_SHA256="${IPR_DEMOSAIC_SHA256}" IPR_CAMERA_DENOISE_SHA256="${IPR_CAMERA_DENOISE_SHA256}")
add_test(NAME rawBenchCfaPath COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_cfa_path_bench.py" $<TARGET_FILE:iprCfaPathBench>)
