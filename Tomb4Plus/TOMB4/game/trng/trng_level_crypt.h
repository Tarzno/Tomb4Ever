#pragma once
#include <stdint.h>

// TRNG "crypted" level files (magic `TR4c`, log 593). NG_Center's level
// protection leaves the container layout untouched and scrambles only the
// HEAD of each zlib stream - the first 0x63 bytes of every compressed block.
// The reader has to undo that before Decompress(), block by block, in FILE
// order: 32-bit textures (1), 16-bit textures (2, which this port skips but
// still counts), the font/sky page (3), geometry (4). Decoded from
// Tomb_NextGeneration.dll 1.2.2.6, routine 0x1002dd9d, tables 0x1011359c /
// 0x10113bcc.
void NGLevelCryptSetEncrypted(bool encrypted);
bool NGLevelCryptIsEncrypted(void);
// `block_number` is 1-based and counts every compressed block in the file,
// skipped ones included. `compressed_size` is the block's own compressed size
// - both select the key rows, so a wrong value inflates as garbage.
void NGLevelDecryptBlock(void* data, uint32_t compressed_size, int32_t block_number);
