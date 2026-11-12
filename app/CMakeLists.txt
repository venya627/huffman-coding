add_executable(app "src/main.c")
target_link_libraries(app PRIVATE core)
set_target_properties(app PROPERTIES OUTPUT_NAME "huffman")
