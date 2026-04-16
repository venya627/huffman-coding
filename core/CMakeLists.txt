add_library(huffman "src/huffman.c")
target_compile_features(huffman PRIVATE c_std_99)
target_include_directories(huffman PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
