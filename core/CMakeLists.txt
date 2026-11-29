add_library(core "${CMAKE_CURRENT_SOURCE_DIR}/src/huffman.c")
target_include_directories(core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(core PRIVATE m)
set_target_properties(core PROPERTIES OUTPUT_NAME "huffman")
