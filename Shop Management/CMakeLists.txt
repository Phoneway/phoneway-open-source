cmake_minimum_required(VERSION 3.25)
project(PhonewayShopManagement VERSION 1.1.0 LANGUAGES CXX RC)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT MSVC)
    message(FATAL_ERROR "A Windows x64 MSVC-compatible build environment is required.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(shop_engine STATIC src/shop_engine.cpp)
target_include_directories(shop_engine PUBLIC src)

add_executable(PhonewayShopManagement WIN32 src/main.cpp src/version.rc)
target_link_libraries(PhonewayShopManagement PRIVATE shop_engine comctl32 user32 gdi32 comdlg32 shell32 ole32 dwmapi)
target_include_directories(PhonewayShopManagement PRIVATE assets native-ui)
target_compile_definitions(shop_engine PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_definitions(PhonewayShopManagement PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_options(PhonewayShopManagement PRIVATE /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /MANIFEST:EMBED "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest")

enable_testing()
add_executable(shop_tests tests/shop_tests.cpp)
target_link_libraries(shop_tests PRIVATE shop_engine)
add_test(NAME shop_tests COMMAND shop_tests)

foreach(target shop_engine PhonewayShopManagement shop_tests)
    target_compile_options(${target} PRIVATE /W4 /utf-8 /sdl /guard:cf)
endforeach()
target_link_options(shop_tests PRIVATE /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF)
