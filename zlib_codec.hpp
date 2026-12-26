#pragma once
#include <vector>
#include <string>
#include <cstdint>
#include <stdexcept>
#include <zlib.h>

class ZLibCodec {
public:
    static std::vector<uint8_t> compress(const std::vector<uint8_t>& input,
                                         int level = Z_DEFAULT_COMPRESSION) {
        uLongf bound = compressBound(static_cast<uLong>(input.size()));
        std::vector<uint8_t> out(bound);
        int res = compress2(out.data(), &bound,
                            input.data(), static_cast<uLong>(input.size()),
                            level);
        if (res != Z_OK)
            throw std::runtime_error("zlib compress2 failed, code=" + std::to_string(res));
        out.resize(bound);
        return out;
    }

    static std::vector<uint8_t> decompress(const std::vector<uint8_t>& input,
                                           size_t originalSize) {
        std::vector<uint8_t> out(originalSize);
        uLongf outSize = static_cast<uLongf>(originalSize);
        int res = uncompress(out.data(), &outSize,
                             input.data(), static_cast<uLong>(input.size()));
        if (res != Z_OK)
            throw std::runtime_error("zlib uncompress failed, code=" + std::to_string(res));
        out.resize(outSize);
        return out;
    }

    static uint32_t crc32(const std::vector<uint8_t>& data) {
        return static_cast<uint32_t>(
            ::crc32(0L, data.data(), static_cast<uInt>(data.size())));
    }
};