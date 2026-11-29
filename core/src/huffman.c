/*
 * Copyright (c) 2026 Veniamin Matviichuk
 *
 * This software is provided under the MIT License.
 * See the LICENSE file in the project root for more information.
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>
#include <sys/types.h>
#include "huffman.h"

/*
Header encoding

	Encoding options:
		- classic Huffman
		- package-merge (length-limited Huffman)

	Header options and header size (in bits) for N symbols used and max
	length L:
		- canonical explicit tree (tree encoding only):
		    8 + 8 * N + N + (N - 1) = 10 * N + 7
		- canonical symbol-length pairs:
		    8 + 8 * N + ceil(log2(L + 1)) * N = (8 + ceil(log2(L + 1))) * N + 8
		- canonical grouped by lengths:
		    8 * L + 8 * N = 8 * (L + N)
		- canonical array of lengths:
		    256 * ceil(log2(L + 1))

	Explanations for header sizes:
		- canonical explicit tree:
			1 byte for symbol count
			N bytes for symbols
			N bits for leaf nodes and (N - 1) bits for internal nodes

		- canonical symbol-length pairs:
			1 byte for symbol count
			N bytes for symbols
			ceil(log2(L + 1)) bits per symbol to encode lengths

		- canonical grouped by lengths:
			1 byte per length for count of symbols of that length
			N bytes for symbols

		- canonical array of lengths:
			ceil(log2(L + 1)) bits per symbol for all 256 alphabet entries

	Using the equations and solving for the best encoding method results in
	this logic:
		if pure_huffman:
			if N > 204:
				use canonical_lengths_array
			else:
				use canonical_explicit_tree
		else if N > 32 * ceil(log2(L + 1)) - L:
			use canonical_lengths_array
		else if N > (8 * L - 8) / ceil(log2(L + 1)):
			use canonical_lengths_grouping
		else:
			use canonical_symbol_length_pairs

Although in practice, only code length limits of the form 2^n-1 are useful,
since for a given number of bits to encode lengths, you choose the largest
limit that fits into those bits.

Given a sorted list of symbols by frequency and a maximum code length L:
    Step 1:
        - Start with depth d=1
        - The initial working list is the symbols array (d=0)
    Step 2:
        - At depth d, create packages from the current working list, which is
        the sorted union of the original symbols array and the packages from
        the previous depth (rather than materializing this union, a two-pointer
        merge is used)
        - Pair the two smallest elements to form a package
        - Pair the next two smallest elements to form another package
        - The weight of each package is the sum of the weights of the merged
        elements
        - Continue until all elements have been processed
        - If there's an odd number of elements, omit the last one
    Step 3:
        - Perform step 2 for L total iterations
    Step 4:
        - Traverse the final packages
        - The number of times a symbol appears is its assigned code length
*/

// Planned to have major version 1 to be when I implement run-length encoding and dictionary
// compression
#define MAJOR_VERSION 0 // 0-1
#define MINOR_VERSION 1 // 0-3

/*
Version history:
Minor 1: Fixed a bug when calculating compressed header size for symbol-length pairs header method
         Changed versioning approach
         Added codes to debug information when decoding
*/

#define LENGTH_LIMIT 15
#define IO_BUFFER_SIZE 2048
#define SIGNATURE_BYTES_COUNT 5

typedef enum HeaderEncoding {
    ARRAY_HEADER,
    GROUPS_HEADER,
    PAIRS_HEADER
} HeaderEncoding;

typedef struct Package {
    uint64_t weight;
    uint8_t left;
    uint8_t right;
    uint8_t is_left_element; // 1 if the left index points to an element, 0 if package
    uint8_t is_right_element; // 1 if the right index points to an element, 0 if package
} Package;

typedef struct Symbol {
    uint8_t symbol;
    uint8_t code_length;
} Symbol;

typedef struct SymbolSet {
    Symbol array[256];
    uint16_t size;
} SymbolSet;

typedef struct Code {
    uint16_t bits;
    uint8_t length;
} Code;

typedef struct CodeLengthDescription {
    uint16_t base_code; // First canonical code of this length
    uint8_t base_index; // Index of the code into the sorted symbols list
    uint8_t count;
} CodeLengthDescription;

static FILE *logger = NULL;

static int64_t compare_frequency(Symbol *a, Symbol *b, uint32_t *frequencies)
{
    int64_t d = (int64_t) frequencies[a->symbol] - (int64_t) frequencies[b->symbol];
    if (d == 0) {
        return a->symbol - b->symbol;
    }
    return d;
}

static int64_t compare_code_length(Symbol *a, Symbol *b, uint32_t *unused)
{
    int64_t d = (int64_t) a->code_length - (int64_t) b->code_length;
    if (d == 0) {
        return (int64_t) a->symbol - (int64_t) b->symbol;
    }
    return d;
}

static uint8_t hoares_partition(SymbolSet *symbols, uint32_t *frequencies, uint8_t i, uint8_t j,
                                int64_t (*compare)(Symbol *, Symbol *, uint32_t *))
{
    Symbol pivot = symbols->array[i];
    while (1) {
        while (compare(symbols->array + i, &pivot, frequencies) < 0) {
            i++;
        }
        while (compare(symbols->array + j, &pivot, frequencies) > 0) {
            j--;
        }
        if (i >= j) {
            return j;
        }
        Symbol temp = symbols->array[i];
        symbols->array[i] = symbols->array[j];
        symbols->array[j] = temp;
    }
}

static void symbols_sort(SymbolSet *symbols, uint32_t *frequencies, uint8_t i, uint8_t j,
                         int64_t (*compare)(Symbol *, Symbol *, uint32_t *))
{
    if (i < j) {
        uint8_t pivot = hoares_partition(symbols, frequencies, i, j, compare);
        symbols_sort(symbols, frequencies, i, pivot, compare);
        symbols_sort(symbols, frequencies, pivot + 1, j, compare);
    }
}

static void package_merge(SymbolSet *symbols, uint32_t *frequencies)
{
    const uint8_t MAX_PACKAGES_PER_DEPTH = symbols->size - 1; // (2*N-1)/2
    Package *packages =
        (Package *) malloc((MAX_PACKAGES_PER_DEPTH * LENGTH_LIMIT) * sizeof(Package));
#define PACKAGE(d, p) packages[(d) * MAX_PACKAGES_PER_DEPTH + (p)]
    // Creating packages for depth 1
    for (uint16_t e = 0, p = 0; e + 1 < symbols->size; e += 2, p++) {
        packages[p].weight =
            frequencies[symbols->array[e].symbol] + frequencies[symbols->array[e + 1].symbol];
        packages[p].left = e;
        packages[p].right = e + 1;
        packages[p].is_left_element = 1;
        packages[p].is_right_element = 1;
    }
    // Set of packages at depth L is the solution
    uint8_t packages_count = symbols->size / 2;
    for (uint8_t d = 0; d + 1 < LENGTH_LIMIT; d++) {
        uint8_t next_depth_packages_count = (symbols->size + packages_count) / 2;
        for (uint16_t i = 0, e = 0, p = 0; i < next_depth_packages_count; i++) {
            // Notice that this implementation chooses packages over elements in tiebreakers
            if (e + 1 < symbols->size &&
                frequencies[symbols->array[e + 1].symbol] < PACKAGE(d, p).weight) {
                // e1 <= e2 < p1 <= p2, merge e1 and e2
                PACKAGE(d + 1, i).weight = frequencies[symbols->array[e].symbol] +
                                           frequencies[symbols->array[e + 1].symbol];
                PACKAGE(d + 1, i).left = e;
                PACKAGE(d + 1, i).right = e + 1;
                PACKAGE(d + 1, i).is_left_element = 1;
                PACKAGE(d + 1, i).is_right_element = 1;
                e += 2;
            } else if (p + 1 < packages_count &&
                       (e >= symbols->size ||
                        frequencies[symbols->array[e].symbol] >= PACKAGE(d, p + 1).weight)) {
                // p1 <= p2 <= e1 <= e2 or all elements have already been packaged, merge p1 and p2
                PACKAGE(d + 1, i).weight = PACKAGE(d, p).weight + PACKAGE(d, p + 1).weight;
                PACKAGE(d + 1, i).left = p;
                PACKAGE(d + 1, i).right = p + 1;
                PACKAGE(d + 1, i).is_left_element = 0;
                PACKAGE(d + 1, i).is_right_element = 0;
                p += 2;
            } else {
                // e1 < p2 && e2 >= p1, merge e1 and p1
                PACKAGE(d + 1, i).weight =
                    frequencies[symbols->array[e].symbol] + PACKAGE(d, p).weight;
                PACKAGE(d + 1, i).left = e;
                PACKAGE(d + 1, i).right = p;
                PACKAGE(d + 1, i).is_left_element = 1;
                PACKAGE(d + 1, i).is_right_element = 0;
                e++;
                p++;
            }
        }
        packages_count = next_depth_packages_count;
    }
    uint8_t indices[LENGTH_LIMIT - 1]; // Maximum of L-1 packages need to be pushed on the stack
    for (uint8_t p = 0, d = LENGTH_LIMIT - 1, s = 0; p < packages_count; p++) {
        while (PACKAGE(d, p).is_left_element == 0) {
            indices[s++] = p;
            p = PACKAGE(d, p).left;
            d--;
        }
        symbols->array[PACKAGE(d, p).left].code_length++;
        while (1) {
            if (PACKAGE(d, p).is_right_element == 0) {
                indices[s++] = p;
                p = PACKAGE(d, p).right;
                d--;
                while (PACKAGE(d, p).is_left_element == 0) {
                    indices[s++] = p;
                    p = PACKAGE(d, p).left;
                    d--;
                }
                symbols->array[PACKAGE(d, p).left].code_length++;
            } else {
                symbols->array[PACKAGE(d, p).right].code_length++;
                while (s != 0 && p == PACKAGE(d + 1, indices[s - 1]).right) {
                    p = indices[--s];
                    d++;
                }
                if (s == 0) {
                    break; // At this point d=L-1, s=0, and p=i once again
                }
                p = indices[--s];
                d++;
            }
        }
    }
    free(packages);
}

static Symbol *decode_symbol(SymbolSet *symbols, CodeLengthDescription *lengths,
                             uint32_t bit_buffer, uint8_t limit)
{
    for (uint8_t l = 0; l < limit; l++) {
        uint16_t bits = bit_buffer >> (32 - l - 1);
        // Code must be greater than or equal to the first canonical code of this length and
        // smaller than or equal to the last canonical code of this length
        if (lengths[l].count != 0 && bits >= lengths[l].base_code &&
            bits <= lengths[l].base_code + lengths[l].count - 1) {
            return symbols->array + lengths[l].base_index + bits - lengths[l].base_code;
        }
    }
    return NULL;
}

static uint64_t compute_theoretical_data_compression(uint32_t *frequencies, uint64_t count)
{
    // Returns the best theoretical source compression in bits
    double entropy = 0;
    for (uint16_t i = 0; i < 256; i++) {
        if (frequencies[i] > 0) {
            double weight = frequencies[i] / (double) count;
            entropy += weight * log2(weight);
        }
    }
    entropy *= -1;
    return (uint64_t) ceil(entropy * (double) count);
}

static char *code_to_string(uint16_t code, uint8_t length, char *buffer)
{
    // Buffer size is guaranteed to be LENGTH_LIMIT + 1
    for (uint8_t i = 0; i < length; i++) {
        buffer[length - i - 1] = '0' + (code >> i & 1);
    }
    buffer[length] = '\0';
    return buffer;
}

void set_logger(FILE *file)
{
    logger = file;
}

ExitCode huffman_encode(FILE *input, FILE *output)
{
    uint8_t read_buffer[IO_BUFFER_SIZE];
    uint32_t frequencies[256] = { 0 };
    uint16_t bytes_read;
    while (!feof(input)) {
        bytes_read = fread(read_buffer, 1, IO_BUFFER_SIZE, input);
        if (ferror(input)) {
            return IO_ERROR;
        }
        for (uint16_t ri = 0; ri < bytes_read; ri++) {
            frequencies[read_buffer[ri]]++;
        }
    }
    uint64_t source_file_size = ftell(input);
    if (source_file_size == 0) {
        return EMPTY_FILE;
    }
    SymbolSet symbols = { 0 };
    for (uint16_t i = 0; i < 256; i++) {
        if (frequencies[i] > 0) {
            symbols.array[symbols.size++].symbol = i;
        }
    }
    symbols_sort(&symbols, frequencies, 0, symbols.size - 1, &compare_frequency);
    package_merge(&symbols, frequencies);
    symbols_sort(&symbols, NULL, 0, symbols.size - 1, &compare_code_length);
    // Determine the header encoding method and whether compression is beneficial
    HeaderEncoding header;
    uint64_t compressed_size_bits = 0;
    uint16_t header_size_bits;
    for (uint16_t i = 0; i < symbols.size; i++) {
        compressed_size_bits +=
            (uint64_t) symbols.array[i].code_length * frequencies[symbols.array[i].symbol];
    }
    if (symbols.size > 113) { // These are the derivations from the documentation
        header = ARRAY_HEADER;
        header_size_bits = 8 * (SIGNATURE_BYTES_COUNT + 128);
    } else if (symbols.size > 28) {
        header = GROUPS_HEADER;
        header_size_bits = 8 * (SIGNATURE_BYTES_COUNT + LENGTH_LIMIT + symbols.size);
    } else {
        header = PAIRS_HEADER;
        header_size_bits = 8 * SIGNATURE_BYTES_COUNT + 12 * symbols.size + 8;
    }
    uint64_t compressed_file_size = (header_size_bits + compressed_size_bits + 7) / 8;
    if (compressed_file_size >= source_file_size) {
        return NO_COMPRESSION_GAIN;
    }
    // Construct the canonical codebook
    Code codebook[256] = { 0 };
    Code previous = { 0, symbols.array[0].code_length };
    codebook[symbols.array[0].symbol] = previous;
    for (uint16_t i = 1; i < symbols.size; i++) {
        Symbol s = symbols.array[i];
        codebook[s.symbol].bits = (previous.bits + 1) << (s.code_length - previous.length);
        codebook[s.symbol].length = s.code_length;
        previous = codebook[s.symbol];
    }
    uint8_t write_buffer[IO_BUFFER_SIZE];
    uint16_t wi = SIGNATURE_BYTES_COUNT; // Past the signature
    uint32_t bit_buffer = 0;
    uint8_t bit_buffer_size = 0;
    // .huff file format: 'HUFF' Vvv ppp hh
    // V is major version, v is minor version
    // p is for padding bits in the last byte
    // h is for header encoding method
    write_buffer[0] = 'H';
    write_buffer[1] = 'U';
    write_buffer[2] = 'F';
    write_buffer[3] = 'F';
    if (header == ARRAY_HEADER) {
        for (uint8_t i = 0; i < 128; i++) {
            write_buffer[wi++] = codebook[i * 2].length << 4 | codebook[i * 2 + 1].length;
        }
    } else if (header == GROUPS_HEADER) {
        uint8_t length = 1;
        uint16_t temp_index = wi++;
        uint8_t count = 0;
        // Only length 8 can contain all 256 symbols, but we do not compress in this case
        for (uint16_t i = 0; i < symbols.size;) {
            if (symbols.array[i].code_length == length) {
                write_buffer[wi++] = symbols.array[i].symbol;
                count++;
                i++;
            } else {
                write_buffer[temp_index] = count;
                length++;
                temp_index = wi++;
                count = 0;
            }
        }
        write_buffer[temp_index] = count;
        while (length < LENGTH_LIMIT) {
            write_buffer[wi++] = 0; // Remaining lengths have counts of zero
            length++;
        }
    } else {
        // Remap 1-256 to 0-255 since if N=0 it is an empty file and no compression is needed
        write_buffer[wi++] = symbols.size - 1;
        for (uint16_t i = 0; i < symbols.size; i++) {
            write_buffer[wi++] = symbols.array[i].symbol;
        }
        for (uint16_t i = 0;; i += 2) {
            // If N is even, the loop stops here
            if (i == symbols.size) {
                break;
            }
            // If N is odd, the last code length is saved into the bit buffer
            if (i == symbols.size - 1) {
                bit_buffer = (uint32_t) symbols.array[i].code_length << 28;
                bit_buffer_size = 4;
                break;
            }
            write_buffer[wi++] = symbols.array[i].code_length << 4 |
                                 symbols.array[i + 1].code_length;
        }
    }
    if (fseek(input, 0, SEEK_SET)) {
        return IO_ERROR;
    }
    while (!feof(input)) {
        bytes_read = fread(read_buffer, 1, IO_BUFFER_SIZE, input);
        if (ferror(input)) {
            return IO_ERROR;
        }
        for (uint16_t ri = 0; ri < bytes_read; ri++) {
            uint8_t symbol = read_buffer[ri];
            // This preserves the order of the constructed codes; writes most significant byte to
            // least significant byte
            bit_buffer |= (uint32_t) codebook[symbol].bits
                          << (32 - bit_buffer_size - codebook[symbol].length);
            bit_buffer_size += codebook[symbol].length;
            while (bit_buffer_size >= 8) {
                // Grabs the most significant byte
                write_buffer[wi++] = bit_buffer >> 24;
                bit_buffer <<= 8;
                bit_buffer_size -= 8;
                if (wi == IO_BUFFER_SIZE) {
                    if (fwrite(write_buffer, 1, IO_BUFFER_SIZE, output) < IO_BUFFER_SIZE) {
                        return IO_ERROR;
                    }
                    wi = 0;
                }
            }
        }
    }
    // Flush the control byte and any remaining bits
    uint8_t control_byte = (MAJOR_VERSION << 2 | MINOR_VERSION) << 5 | header;
    uint8_t padding_bits_count = 0;
    if (bit_buffer_size != 0) {
        write_buffer[wi++] = bit_buffer >> 24;
        // Bit buffer size never exceeds 7 here
        padding_bits_count = 8 - bit_buffer_size;
        control_byte |= padding_bits_count << 2;
    }
    if (wi != 0) {
        if (fwrite(write_buffer, 1, wi, output) < wi) {
            return IO_ERROR;
        }
    }
    fseek(output, 4, SEEK_SET);
    fputc(control_byte, output);
    // Debug mode
    if (logger != NULL) {
        fprintf(logger,
                "Library version: %u.%u\n"
                "Number of padding bits: %hhu\n"
                "Header encoding method: %u\n"
                "Source file size (bytes): %lu\n"
                "Compressed file size (bytes): %lu\n"
                "Header size (bits): %hu\n"
                "Compressed data size (bits): %lu\n"
                "Theoretical compressed data size (bits): %lu\n"
                "Distinct symbols count: %hu\n",
                MAJOR_VERSION, MINOR_VERSION, padding_bits_count, header, source_file_size,
                compressed_file_size, header_size_bits, compressed_size_bits,
                compute_theoretical_data_compression(frequencies, source_file_size), symbols.size);
        if (ferror(logger)) {
            return IO_ERROR;
        }
        for (uint16_t i = 0; i < symbols.size; i++) {
            char buf[LENGTH_LIMIT + 1];
            uint8_t s = symbols.array[i].symbol;
            fprintf(logger, "Symbol: 0x%02hhX, frequency: %u, code length: %hhu, code: %s\n", s,
                    frequencies[s], codebook[s].length,
                    code_to_string(codebook[s].bits, codebook[s].length, buf));
            if (ferror(logger)) {
                return IO_ERROR;
            }
        }
    }
    return SUCCESS;
}

ExitCode huffman_decode(FILE *input, FILE *output)
{
    uint8_t read_buffer[IO_BUFFER_SIZE];
    uint16_t ri = SIGNATURE_BYTES_COUNT; // Past the file signature
    uint16_t bytes_read = fread(read_buffer, 1, IO_BUFFER_SIZE, input);
    uint64_t source_file_size = bytes_read;
    if (ferror(input)) {
        return IO_ERROR;
    }
    if (bytes_read == 0) {
        return EMPTY_FILE;
    }
    if (bytes_read < 5 || read_buffer[0] != 'H' || read_buffer[1] != 'U' || read_buffer[2] != 'F' ||
        read_buffer[3] != 'F') {
        return INVALID_FILE_FORMAT;
    }
    uint8_t version = read_buffer[4] >> 5;
    uint8_t major_version = version >> 2;
    uint8_t minor_version = version & 0x03;
    uint8_t padding_bits_count = read_buffer[4] >> 2 & 0x07;
    HeaderEncoding header = read_buffer[4] & 0x03;
    if (major_version > MAJOR_VERSION) { // Backwards compatible
        return UNSUPPORTED_VERSION;
    }
    SymbolSet symbols = { 0 };
    uint32_t bit_buffer = 0;
    uint8_t bit_buffer_size = 0;
    switch (header) {
        case ARRAY_HEADER:
            if (bytes_read < 133) { // 128 + 5
                return INVALID_FILE_FORMAT;
            }
            for (uint8_t i = 0; i < 128; i++) {
                uint8_t length = read_buffer[ri] >> 4;
                if (length > 0) {
                    symbols.array[symbols.size].symbol = 2 * i;
                    symbols.array[symbols.size++].code_length = length;
                }
                length = read_buffer[ri++] & 0x0F;
                if (length > 0) {
                    symbols.array[symbols.size].symbol = 2 * i + 1;
                    symbols.array[symbols.size++].code_length = length;
                }
            }
            symbols_sort(&symbols, NULL, 0, symbols.size - 1, &compare_code_length);
            break;
        case GROUPS_HEADER: // Groups and pairs preserve the sorted order of the symbols
            for (uint8_t length = 1; length <= LENGTH_LIMIT; length++) {
                if (ri == bytes_read) {
                    return INVALID_FILE_FORMAT;
                }
                uint8_t count = read_buffer[ri++]; // At most 255
                if (ri + count > bytes_read) {
                    return INVALID_FILE_FORMAT;
                }
                for (uint8_t i = 0; i < count; i++) {
                    symbols.array[symbols.size].symbol = read_buffer[ri++];
                    symbols.array[symbols.size++].code_length = length;
                }
            }
            break;
        case PAIRS_HEADER:
            if (ri == bytes_read) {
                return INVALID_FILE_FORMAT;
            }
            symbols.size = read_buffer[ri++] + 1; // Remap 0-255 back to 1-256
            if (ri + symbols.size + (symbols.size + 1) / 2 > bytes_read) {
                return INVALID_FILE_FORMAT;
            }
            for (uint16_t i = 0; i < symbols.size; i++) {
                symbols.array[i].symbol = read_buffer[ri++];
            }
            for (uint16_t i = 0;; i += 2) {
                if (i == symbols.size) { // If N is even
                    break;
                }
                if (i == symbols.size - 1) { // If N is odd
                    symbols.array[i].code_length = read_buffer[ri] >> 4;
                    // Save lower 4 bits to the bit buffer
                    bit_buffer = (uint32_t) (read_buffer[ri++] & 0x0F) << 28;
                    bit_buffer_size += 4;
                    break;
                }
                symbols.array[i].code_length = read_buffer[ri] >> 4;
                symbols.array[i + 1].code_length = read_buffer[ri++] & 0x0F;
            }
            break;
        default:
            return INVALID_FILE_FORMAT;
    }
    // Reconstructing the canonical codes
    CodeLengthDescription lengths[LENGTH_LIMIT] = { 0 }; // Remap: index = length - 1
    Code previous = { 0, symbols.array[0].code_length };
    lengths[symbols.array[0].code_length - 1].count = 1;
    for (uint16_t i = 1; i < symbols.size; i++) {
        uint8_t l = symbols.array[i].code_length;
        uint16_t c = (previous.bits + 1) << (l - previous.length);
        if (l > previous.length) {
            lengths[l - 1].base_code = c;
            lengths[l - 1].base_index = i;
        }
        previous.bits = c;
        previous.length = l;
        lengths[l - 1].count++;
    }
    // Decoding
    uint8_t write_buffer[IO_BUFFER_SIZE];
    uint16_t wi = 0;
    uint64_t decompressed_file_size = 0;
#define WRITE_SYMBOL(s)                                                             \
    do {                                                                            \
        if ((s) == NULL) {                                                          \
            return INVALID_FILE_FORMAT;                                             \
        }                                                                           \
        if (wi == IO_BUFFER_SIZE) {                                                 \
            if (fwrite(write_buffer, 1, IO_BUFFER_SIZE, output) < IO_BUFFER_SIZE) { \
                return IO_ERROR;                                                    \
            }                                                                       \
            wi = 0;                                                                 \
            decompressed_file_size += IO_BUFFER_SIZE;                               \
        }                                                                           \
        write_buffer[wi++] = (s)->symbol;                                           \
        bit_buffer <<= (s)->code_length;                                            \
        bit_buffer_size -= (s)->code_length;                                        \
    } while (0)
    while (1) {
        while (bit_buffer_size < 15) {
            if (ri == bytes_read) {
                bytes_read = fread(read_buffer, 1, IO_BUFFER_SIZE, input);
                ri = 0;
                source_file_size += bytes_read;
                if (ferror(input)) {
                    return IO_ERROR;
                }
                if (bytes_read == 0) {
                    // Drain the bit buffer
                    while (bit_buffer_size != 0) {
                        // Bit buffer size is always smaller than LENGTH_LIMIT here
                        Symbol *s = decode_symbol(&symbols, lengths, bit_buffer, bit_buffer_size);
                        WRITE_SYMBOL(s);
                    }
                    if (wi != 0) {
                        if (fwrite(write_buffer, 1, wi, output) < wi) {
                            return IO_ERROR;
                        }
                        decompressed_file_size += wi;
                    }
                    if (logger != NULL) { // Debug mode
                        fprintf(logger,
                                "Library version: %hhu.%hhu\n"
                                "Number of padding bits: %hhu\n"
                                "Header encoding method: %hhu\n"
                                "Encoded file size (bytes): %lu\n"
                                "Decompressed file size (bytes): %lu\n"
                                "Distinct symbols count: %hu\n",
                                major_version, minor_version, padding_bits_count, header,
                                source_file_size, decompressed_file_size, symbols.size);
                        if (ferror(logger)) {
                            return IO_ERROR;
                        }
                        for (uint16_t i = 0; i < symbols.size; i++) {
                            char buf[LENGTH_LIMIT + 1];
                            Symbol s = symbols.array[i];
                            fprintf(logger, "Symbol: 0x%02hhX, code length: %hhu, code: %s\n",
                                    s.symbol, s.code_length,
                                    code_to_string(lengths[s.code_length - 1].base_code + i -
                                                       lengths[s.code_length - 1].base_index,
                                                   s.code_length, buf));
                            if (ferror(logger)) {
                                return IO_ERROR;
                            }
                        }
                    }
                    return SUCCESS; // Finished
                }
            }
            bit_buffer |= (uint32_t) read_buffer[ri++] << (24 - bit_buffer_size);
            bit_buffer_size += 8;
            if (feof(input) && ri == bytes_read) { // Adjust bit buffer on the last byte
                bit_buffer_size -= padding_bits_count;
            }
        }
        Symbol *symbol = decode_symbol(&symbols, lengths, bit_buffer, LENGTH_LIMIT);
        WRITE_SYMBOL(symbol);
    }
}
