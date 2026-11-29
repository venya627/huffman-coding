add_executable(app "${CMAKE_CURRENT_SOURCE_DIR}/src/main.c")
target_link_libraries(app PRIVATE core)
set_target_properties(app PROPERTIES OUTPUT_NAME "huffman")
