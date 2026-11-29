/*
 * Copyright (c) 2026 Veniamin Matviichuk
 *
 * This software is provided under the MIT License.
 * See the LICENSE file in the project root for more information.
 */

#include <string.h>
#include "huffman.h"

#define HELP_MESSAGE                                                                            \
    "Usage:\n"                                                                                  \
    " huffman <command> [options] <input> <output>\n\n"                                         \
    "Commands:\n"                                                                               \
    " encode               Encode the input file\n"                                             \
    " decode               Decode the input file\n\n"                                           \
    "Options:\n"                                                                                \
    " -f, --force          Force overwrite if a file with the same path as the output exists\n" \
    "                      Without this option, the program exits with an error in such case\n" \
    " -d, --debug          Prints additional information about Huffman encoding/decoding to\n"  \
    "                      stdout\n"                                                            \
    " -h, --help           Prints this help message and exits\n"                                \
    "                      Can be used without providing any other arguments\n\n"               \
    "Arguments:\n"                                                                              \
    " <input>              Path to the input file\n"                                            \
    " <output>             Path to the output file\n"

#define ENCODING_MODE 0
#define DECODING_MODE 1

int main(int argc, char **argv)
{
    unsigned char mode;
    unsigned char force = 0;
    if (argc == 1) {
        fputs("Use -h or --help option for usage instructions\n", stderr);
        return 1;
    }
    if (strcmp(argv[1], "encode") == 0) {
        mode = ENCODING_MODE;
    } else if (strcmp(argv[1], "decode") == 0) {
        mode = DECODING_MODE;
    } else if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        fputs(HELP_MESSAGE, stdout);
        return 0;
    } else {
        fprintf(stderr, "Unrecognized command: '%s'\n", argv[1]);
        return 1;
    }
    int i = 2;
    for (; i < argc && argv[i][0] == '-'; i++) {
        char *option = argv[i];
        if (strcmp(option, "--force") == 0 || strcmp(option, "-f") == 0) {
            force = 1;
        } else if (strcmp(option, "--help") == 0 || strcmp(option, "-h") == 0) {
            fputs(HELP_MESSAGE, stdout);
            return 0;
        } else if (strcmp(option, "--debug") == 0 || strcmp(option, "-d") == 0) {
            set_logger(stdout);
        } else {
            fprintf(stderr, "Unrecognized option: '%s'\n", option);
            return 1;
        }
    }
    if (i + 1 == argc) {
        fputs("Insufficient number of arguments\n", stderr);
        return 1;
    }
    char *input_path = argv[i];
    char *output_path = argv[i + 1];
    FILE *in = fopen(input_path, "rb");
    if (in == NULL) {
        fprintf(stderr, "Unable to open the input file: %s\n", input_path);
        return 1;
    }
    FILE *out;
    if (force) {
        out = fopen(output_path, "wb");
        if (out == NULL) {
            fprintf(stderr, "Unable to open the output file: %s\n", output_path);
            return 1;
        }
    } else {
        out = fopen(output_path, "wbx");
        if (out == NULL) {
            fprintf(stderr, "Output file already exists or unable to create: %s\n", output_path);
            return 1;
        }
    }
    ExitCode exit_code = mode == ENCODING_MODE ? huffman_encode(in, out) : huffman_decode(in, out);
    if (fclose(in)) {
        fputs("Could not close the input file\n", stderr);
        return 1;
    }
    if (fclose(out)) {
        fputs("Could not close the output file\n", stderr);
        return 1;
    }
    switch (exit_code) {
        case SUCCESS:
            return 0;
        case IO_ERROR:
            fputs("I/O error occurred\n", stderr);
            break;
        case EMPTY_FILE:
            fputs("Input file is empty\n", stderr);
            break;
        case NO_COMPRESSION_GAIN:
            fputs("Encoding would not reduce file size\n", stderr);
            break;
        case INVALID_FILE_FORMAT:
            fputs("Input file is not a valid Huffman-encoded file\n", stderr);
            break;
        case UNSUPPORTED_VERSION:
            fputs("Input file was encoded with an unsupported version\n", stderr);
            break;
    }
    // Delete the output file on error
    if (remove(output_path)) {
        fputs("Could not delete the output file on error\n", stderr);
    }
    return 1;
}
