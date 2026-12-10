cmake_minimum_required(VERSION 3.26)
project(unikit VERSION 0.2.0 LANGUAGES CXX)

# Header-only UTF-8 / UTF-16 / UTF-32 library; consumers link unikit::unikit.
add_library(unikit INTERFACE)
add_library(unikit::unikit ALIAS unikit)
target_include_directories(unikit INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(unikit INTERFACE cxx_std_23)

option(UNIKIT_BUILD_TESTS "Build the unikit tests" ${PROJECT_IS_TOP_LEVEL})
if(UNIKIT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
