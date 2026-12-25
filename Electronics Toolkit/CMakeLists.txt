cmake_minimum_required(VERSION 3.25)
project(PhonewayElectronicsToolkit VERSION 1.4.0 LANGUAGES CXX RC)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT MSVC)
    message(FATAL_ERROR "A Windows x64 MSVC-compatible build environment is required.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(calculations STATIC src/calculations.cpp src/advanced.cpp native-core/history.cpp src/report.cpp)
target_include_directories(calculations PUBLIC src native-core)

add_executable(PhonewayElectronicsToolkit WIN32 src/main.cpp src/version.rc)
target_link_libraries(PhonewayElectronicsToolkit PRIVATE calculations comctl32 user32 gdi32 comdlg32 shell32 ole32)
target_include_directories(PhonewayElectronicsToolkit PRIVATE assets native-ui)
target_compile_definitions(calculations PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_definitions(PhonewayElectronicsToolkit PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_options(PhonewayElectronicsToolkit PRIVATE /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /MANIFEST:EMBED "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest")

enable_testing()
add_executable(calculation_tests tests/calculation_tests.cpp)
target_link_libraries(calculation_tests PRIVATE calculations gdi32 user32)
add_test(NAME calculation_tests COMMAND calculation_tests)

foreach(target calculations PhonewayElectronicsToolkit calculation_tests)
    target_compile_options(${target} PRIVATE /W4 /utf-8 /sdl /guard:cf)
endforeach()
target_link_options(calculation_tests PRIVATE /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF)
