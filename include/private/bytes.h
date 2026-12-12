// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <stdint.h>

static inline uint32_t read16(const uint8_t* p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

static inline uint32_t read32(const uint8_t* p)
{
    return read16(p) << 16 | read16(p + 2);
}

static inline void write16(uint8_t* p, uint32_t value)
{
    p[0] = value >> 8;
    p[1] = value;
}

static inline void write32(uint8_t* p, uint32_t value)
{
    write16(p, value >> 16);
    write16(p + 2, value);
}
