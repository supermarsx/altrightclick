/**
 * @file icon_test.cpp
 * @brief Validate the resource icon's directory and encoded payloads.
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using Bytes = std::vector<uint8_t>;

static uint16_t read16(const Bytes &buf, size_t offset) {
    return static_cast<uint16_t>(buf[offset] | (buf[offset + 1] << 8));
}

static uint32_t read32le(const Bytes &buf, size_t offset) {
    uint32_t value = 0;
    for (size_t i = 0; i < 4; ++i)
        value |= static_cast<uint32_t>(buf[offset + i]) << (8 * i);
    return value;
}

static uint32_t read32be(const Bytes &buf, size_t offset) {
    uint32_t value = 0;
    for (size_t i = 0; i < 4; ++i)
        value = (value << 8) | buf[offset + i];
    return value;
}

static bool png_matches(const Bytes &buf, size_t offset, size_t length, int size) {
    const std::array<uint8_t, 8> sig{{0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a}};
    if (length < 33 || !std::equal(sig.begin(), sig.end(), buf.begin() + offset))
        return false;
    const size_t end = offset + length;
    size_t cursor = offset + sig.size();
    if (read32be(buf, cursor) != 13 || read32be(buf, cursor + 4) != 0x49484452 ||
        read32be(buf, cursor + 8) != static_cast<uint32_t>(size) ||
        read32be(buf, cursor + 12) != static_cast<uint32_t>(size))
        return false;
    bool image_data = false;
    while (end - cursor >= 12) {
        const size_t chunk_len = read32be(buf, cursor);
        const uint32_t chunk_type = read32be(buf, cursor + 4);
        if (chunk_len > end - cursor - 12)
            return false;
        cursor += chunk_len + 12;
        if (chunk_type == 0x49444154 && chunk_len != 0)  // IDAT
            image_data = true;
        if (chunk_type == 0x49454e44)  // IEND
            return image_data && chunk_len == 0 && cursor == end;
    }
    return false;
}

static bool dib_matches(const Bytes &buf, size_t offset, size_t length, uint32_t size) {
    const uint32_t mask_stride = ((size + 31) / 32) * 4;
    return length == 40 + size * (size * 4 + mask_stride) &&
           read32le(buf, offset) == 40 && read32le(buf, offset + 4) == size &&
           read32le(buf, offset + 8) == size * 2 && read16(buf, offset + 12) == 1 &&
           read16(buf, offset + 14) == 32 && read32le(buf, offset + 16) == 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "build/x64/altrightclick_multi.ico";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::cerr << "failed to open " << path << "\n";
        return 2;
    }
    const Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::array<int, 5> sizes{{256, 64, 48, 32, 16}};
    const size_t payload_start = 6 + sizes.size() * 16;
    if (data.size() < payload_start || read16(data, 0) != 0 || read16(data, 2) != 1 ||
        read16(data, 4) != sizes.size()) {
        std::cerr << "invalid ICO directory, expected exactly five images\n";
        return 3;
    }
    std::array<bool, 5> found{};
    size_t next_offset = payload_start;
    for (size_t i = 0; i < sizes.size(); ++i) {
        const size_t entry = 6 + i * 16;
        const int width = data[entry] == 0 ? 256 : data[entry];
        const int height = data[entry + 1] == 0 ? 256 : data[entry + 1];
        const auto size = std::find(sizes.begin(), sizes.end(), width);
        const size_t index = static_cast<size_t>(size - sizes.begin());
        if (size == sizes.end() || width != height || found[index] || data[entry + 3] != 0 ||
            read16(data, entry + 4) != 1 || read16(data, entry + 6) != 32) {
            std::cerr << "invalid or duplicate directory entry for " << width << "x" << height << "\n";
            return 4;
        }
        found[index] = true;
        const size_t length = read32le(data, entry + 8);
        const size_t offset = read32le(data, entry + 12);
        if (offset != next_offset || length == 0 || offset > data.size() || length > data.size() - offset) {
            std::cerr << "invalid payload bounds for " << width << "px\n";
            return 5;
        }
        const bool ok = width == 256 ? png_matches(data, offset, length, width)
                                     : dib_matches(data, offset, length, static_cast<uint32_t>(width));
        if (!ok) {
            std::cerr << "unexpected encoded asset for " << width << "px\n";
            return 6;
        }
        next_offset = offset + length;
    }
    if (next_offset != data.size()) {
        std::cerr << "unexpected bytes after icon payloads\n";
        return 7;
    }
    std::cout << "ICO directory and PNG/DIB payloads OK\n";
    return 0;
}
