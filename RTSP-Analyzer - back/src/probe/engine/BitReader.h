#pragma once

#include <cstdint>
#include <vector>

namespace nccs {

/**
 * @brief A simple bit-level reader for H.264/H.265 bitstream parsing.
 */
class BitReader {
public:
    BitReader(const uint8_t* data, int size)
        : m_data(data), m_size(size), m_byteOffset(0), m_bitOffset(0) {}

    /**
     * @brief Read a single bit.
     * @return The bit value (0 or 1).
     */
    uint32_t readBit() {
        if (m_byteOffset >= m_size) return 0;
        
        uint32_t bit = (m_data[m_byteOffset] >> (7 - m_bitOffset)) & 0x01;
        m_bitOffset++;
        if (m_bitOffset == 8) {
            m_bitOffset = 0;
            m_byteOffset++;
        }
        return bit;
    }

    /**
     * @brief Read multiple bits (up to 32).
     * @param count Number of bits to read.
     * @return The value of the bits.
     */
    uint32_t readBits(int count) {
        uint32_t val = 0;
        for (int i = 0; i < count; ++i) {
            val = (val << 1) | readBit();
        }
        return val;
    }

    /**
     * @brief Read Unsigned Exp-Golomb (ue(v)) coded syntax element.
     * @return The decoded value.
     */
    uint32_t readUE() {
        int zeroCount = 0;
        while (readBit() == 0 && zeroCount < 32) {
            zeroCount++;
        }
        
        if (zeroCount == 0) return 0;
        
        uint32_t val = readBits(zeroCount);
        return (1 << zeroCount) - 1 + val;
    }

    /**
     * @brief Read Signed Exp-Golomb (se(v)) coded syntax element.
     * @return The decoded value.
     */
    int32_t readSE() {
        uint32_t ue = readUE();
        if (ue == 0) return 0;
        
        int32_t val = (ue + 1) >> 1;
        if ((ue & 0x01) == 0) {
            val = -val;
        }
        return val;
    }

    /**
     * @brief Skip bits.
     * @param count Number of bits to skip.
     */
    void skipBits(int count) {
        m_byteOffset += (m_bitOffset + count) / 8;
        m_bitOffset = (m_bitOffset + count) % 8;
    }

    bool hasMoreData() const {
        return m_byteOffset < m_size;
    }

private:
    const uint8_t* m_data;
    int m_size;
    int m_byteOffset;
    int m_bitOffset;
};

/**
 * @brief Helper to remove H.264/H.265 emulation prevention bytes (0x000003 -> 0x0000).
 */
inline std::vector<uint8_t> removeEmulationPrevention(const uint8_t* data, int size) {
    std::vector<uint8_t> result;
    result.reserve(size);
    
    for (int i = 0; i < size; ++i) {
        if (i + 2 < size && data[i] == 0x00 && data[i+1] == 0x00 && data[i+2] == 0x03) {
            result.push_back(0x00);
            result.push_back(0x00);
            i += 2; // Skip 0x03
        } else {
            result.push_back(data[i]);
        }
    }
    return result;
}

} // namespace nccs
