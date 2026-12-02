/* SPDX-License-Identifier: GPL-2.0-or-later
 * Bind the repository's unmodified CRC implementation to its zlib API type.
 * Bare-metal newlib uses unsigned long for uint32_t, whereas zlib's uInt is
 * unsigned int. Both are 32 bits on ARM but distinct C types. Include the zlib
 * declaration first, compile the actual LK implementation under an internal
 * name, then convert explicitly at the API boundary. Do not change LK headers.
 * The included source retains its original zlib license and copyright. */
#include <lib/zlib.h>
#define crc32 pcsx_lk_crc32
#include "../../lib/zlib/crc32.c"
#undef crc32

typedef char pcsx_crc_uint_must_be_32_bits[(sizeof(uInt) == 4) ? 1 : -1];
uInt ZEXPORT crc32(uInt crc, const Bytef *buf, uInt len)
{
	return (uInt)pcsx_lk_crc32((uint32_t)crc, buf, len);
}
