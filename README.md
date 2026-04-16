# huffman

A lossless file compression and decompression tool using Huffman coding, written entirely in C.

## Implementation highlights

**Package-merge algorithm** — code length assignment uses the package-merge algorithm, which guarantees an optimal length-limited canonical Huffman code.

**Smart header selection** — the header encoding method is selected automatically based on the number of distinct symbols in the input file.

## Building

From the project's root:

```
cmake -S . -B build
cmake --build build
```

The application and library binaries will be produced in the build directory.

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
