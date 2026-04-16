add_executable(main "src/main.c")
target_compile_features(main PRIVATE c_std_11)
target_link_libraries(main PRIVATE huffman)
