# huffman

A lossless file compression tool implementing [package-merge algorithm](https://en.wikipedia.org/wiki/Package-merge_algorithm), written entirely in C.

## Building

From the project's root:

```
cmake -S . -B build
cmake --build build
```

The application binary will be `build/app/huffman` and the library binary will be `build/core/libhuffman.a`

## Usage

```
Usage:
 huffman <command> [options] <input> [output]

Commands:
 encode               Encode the input file
 decode               Decode the input file

Options:
 -f, --force          Force overwrite if a file with the same path as the output exists
                      Without this option, the program exits with an error in such case
 -d, --debug[=<file>] Prints additional information about Huffman encoding/decoding
                      <file>: Path to the file where debug info will be written
                      If omitted, debug info is written to stderr
 -h, --help           Prints this help message and exits
                      Can be used without providing any other arguments

Arguments:
 <input>             Path to the input file
 <output>            Path to the output file
```

## License

MIT
