#ifndef _VMW_CRC32_H
#define _VMW_CRC32_H
#include <linux/types.h>
static inline u32
crc32_le(u32 crc, unsigned char const *p, size_t len)
{
	size_t i;
	int j;
	for (i = 0; i < len; i++) {
		crc ^= p[i];
		for (j = 0; j < 8; j++)
			crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0);
	}
	return crc;
}
#define crc32(seed, data, length) crc32_le(seed, (unsigned char const *)(data), length)
#endif
