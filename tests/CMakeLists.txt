# Oracle vectors are produced by CPython.
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(UNIKIT_VECTOR_DIR "${CMAKE_CURRENT_BINARY_DIR}/vectors")
add_custom_command(
    OUTPUT "${UNIKIT_VECTOR_DIR}/utf8_vectors.txt" "${UNIKIT_VECTOR_DIR}/utf16_vectors.txt" "${UNIKIT_VECTOR_DIR}/utf32_vectors.txt"
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/gen_unicode_vectors.py" "${UNIKIT_VECTOR_DIR}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gen_unicode_vectors.py"
    COMMENT "Generating Unicode test vectors"
)
add_custom_target(unikit_vectors DEPENDS "${UNIKIT_VECTOR_DIR}/utf8_vectors.txt")

add_executable(unicode_test unicode_test.cpp)
target_link_libraries(unicode_test PRIVATE unikit::unikit)
set_target_properties(unicode_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(unicode_test PRIVATE /W4 /permissive- /utf-8 /EHsc)
else()
    target_compile_options(unicode_test PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_dependencies(unicode_test unikit_vectors)
add_test(NAME unicode_test COMMAND unicode_test "${UNIKIT_VECTOR_DIR}")
