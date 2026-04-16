/*
 * Copyright (c) 2026 Veniamin Matviichuk
 *
 * This software is provided under the MIT License.
 * See the LICENSE file in the project root for more information.
 */

#ifndef HUFFMAN_H
#define HUFFMAN_H

#include <stdio.h>

typedef enum ExitCode {
    /* General */
    SUCCESS,
    IO_ERROR,
    EMPTY_FILE,
    /* Encoding */
    NO_COMPRESSION_GAIN,
    INVALID_FILE_FORMAT,
    /* Decoding */
    UNSUPPORTED_VERSION
} ExitCode;

void set_logger(FILE *file);

ExitCode huffman_encode(FILE *input, FILE *output);

ExitCode huffman_decode(FILE *input, FILE *output);

#endif /* HUFFMAN_H */
