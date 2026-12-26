#include "blazium_jpeg.hpp"

#include <algorithm>
#include <cmath>

namespace blazium {
namespace {

const int kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                         41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                         30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// The tables of ITU T.81, annex K.
const int kLuma[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,  14, 13, 16, 24, 40,  57,
                       69, 56, 14, 17, 22,  29,  51,  87,  80, 62, 18, 22, 37,  56,  68,  109, 103, 77, 24, 35, 55, 64,
                       81, 104, 113, 92, 49, 64, 78,  87,  103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
const int kChroma[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
                         99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                         99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};

const uint8_t kDcCounts[2][16] = {{0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}, {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0}};
const uint8_t kAcCounts[2][16] = {{0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d}, {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77}};
const uint8_t kAcValues[2][162] = {
    {0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81,
     0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18,
     0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
     0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75,
     0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
     0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
     0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5,
     0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa},
    {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08,
     0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25,
     0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47,
     0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74,
     0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
     0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba,
     0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4,
     0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa}};

struct Codes {
    uint16_t code[256] = {};
    uint8_t length[256] = {};

    Codes(const uint8_t* counts, const uint8_t* values) {
        int next = 0;
        int at = 0;
        for (int bits = 1; bits <= 16; ++bits) {
            for (int i = 0; i < counts[bits - 1]; ++i) {
                const int symbol = values ? values[at] : at;
                code[symbol] = static_cast<uint16_t>(next++);
                length[symbol] = static_cast<uint8_t>(bits);
                ++at;
            }
            next <<= 1;
        }
    }
};

struct Writer {
    std::string out;
    uint32_t bits = 0;
    int used = 0;

    void byte(int value) { out.push_back(static_cast<char>(value)); }
    void word(int value) {
        byte(value >> 8);
        byte(value);
    }
    void put(uint32_t value, int count) {
        bits = (bits << count) | (value & ((1u << count) - 1));
        used += count;
        while (used >= 8) {
            const int full = (bits >> (used - 8)) & 0xff;
            byte(full);
            if (full == 0xff) {
                byte(0);
            }
            used -= 8;
        }
    }
};

void put_number(Writer& writer, int value, int size) {
    writer.put(static_cast<uint32_t>(value < 0 ? value + (1 << size) - 1 : value), size);
}

int size_of(int value) {
    int size = 0;
    for (value = std::abs(value); value != 0; value >>= 1) {
        ++size;
    }
    return size;
}

} // namespace

std::string encode_jpeg(const std::vector<uint8_t>& rgb, int width, int height, int quality) {
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535 || rgb.size() < static_cast<size_t>(width) * height * 3) {
        return "";
    }
    quality = std::min(100, std::max(1, quality));
    const int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    int table[2][64];
    for (int i = 0; i < 64; ++i) {
        table[0][i] = std::min(255, std::max(1, (kLuma[i] * scale + 50) / 100));
        table[1][i] = std::min(255, std::max(1, (kChroma[i] * scale + 50) / 100));
    }
    float wave[8][8];
    for (int k = 0; k < 8; ++k) {
        for (int x = 0; x < 8; ++x) {
            wave[k][x] = static_cast<float>((k == 0 ? std::sqrt(0.125) : 0.5) * std::cos((2 * x + 1) * k * 3.14159265358979323846 / 16));
        }
    }
    const Codes dc[2] = {Codes(kDcCounts[0], nullptr), Codes(kDcCounts[1], nullptr)};
    const Codes ac[2] = {Codes(kAcCounts[0], kAcValues[0]), Codes(kAcCounts[1], kAcValues[1])};

    Writer writer;
    writer.out.reserve(rgb.size() / 8);
    writer.word(0xffd8);
    writer.word(0xffe0);
    writer.word(16);
    writer.out.append("JFIF\0\1\1\0\0\1\0\1\0\0", 14);
    for (int t = 0; t < 2; ++t) {
        writer.word(0xffdb);
        writer.word(67);
        writer.byte(t);
        for (int i = 0; i < 64; ++i) {
            writer.byte(table[t][kZigzag[i]]);
        }
    }
    writer.word(0xffc0);
    writer.word(17);
    writer.byte(8);
    writer.word(height);
    writer.word(width);
    writer.byte(3);
    for (int c = 0; c < 3; ++c) {
        writer.byte(c + 1);
        writer.byte(0x11);
        writer.byte(c == 0 ? 0 : 1);
    }
    for (int t = 0; t < 2; ++t) {
        writer.word(0xffc4);
        writer.word(19 + 12);
        writer.byte(t);
        writer.out.append(reinterpret_cast<const char*>(kDcCounts[t]), 16);
        for (int i = 0; i < 12; ++i) {
            writer.byte(i);
        }
        writer.word(0xffc4);
        writer.word(19 + 162);
        writer.byte(0x10 | t);
        writer.out.append(reinterpret_cast<const char*>(kAcCounts[t]), 16);
        writer.out.append(reinterpret_cast<const char*>(kAcValues[t]), 162);
    }
    writer.word(0xffda);
    writer.word(12);
    writer.byte(3);
    for (int c = 0; c < 3; ++c) {
        writer.byte(c + 1);
        writer.byte(c == 0 ? 0x00 : 0x11);
    }
    writer.byte(0);
    writer.byte(63);
    writer.byte(0);

    int last[3] = {};
    for (int top = 0; top < height; top += 8) {
        for (int left = 0; left < width; left += 8) {
            float block[3][64];
            for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                    const uint8_t* from = &rgb[(static_cast<size_t>(std::min(top + y, height - 1)) * width + std::min(left + x, width - 1)) * 3];
                    const float r = from[0];
                    const float g = from[1];
                    const float b = from[2];
                    block[0][y * 8 + x] = 0.299f * r + 0.587f * g + 0.114f * b - 128;
                    block[1][y * 8 + x] = -0.168736f * r - 0.331264f * g + 0.5f * b;
                    block[2][y * 8 + x] = 0.5f * r - 0.418688f * g - 0.081312f * b;
                }
            }
            for (int c = 0; c < 3; ++c) {
                const int kind = c == 0 ? 0 : 1;
                float rows[64];
                for (int y = 0; y < 8; ++y) {
                    for (int k = 0; k < 8; ++k) {
                        float sum = 0;
                        for (int x = 0; x < 8; ++x) {
                            sum += block[c][y * 8 + x] * wave[k][x];
                        }
                        rows[y * 8 + k] = sum;
                    }
                }
                int level[64];
                for (int v = 0; v < 8; ++v) {
                    for (int k = 0; k < 8; ++k) {
                        float sum = 0;
                        for (int y = 0; y < 8; ++y) {
                            sum += rows[y * 8 + k] * wave[v][y];
                        }
                        level[v * 8 + k] = static_cast<int>(std::lround(sum / table[kind][v * 8 + k]));
                    }
                }
                const int change = level[0] - last[c];
                last[c] = level[0];
                int size = size_of(change);
                writer.put(dc[kind].code[size], dc[kind].length[size]);
                put_number(writer, change, size);
                int zeros = 0;
                for (int i = 1; i < 64; ++i) {
                    const int value = level[kZigzag[i]];
                    if (value == 0) {
                        ++zeros;
                        continue;
                    }
                    for (; zeros > 15; zeros -= 16) {
                        writer.put(ac[kind].code[0xf0], ac[kind].length[0xf0]);
                    }
                    size = size_of(value);
                    const int symbol = zeros << 4 | size;
                    writer.put(ac[kind].code[symbol], ac[kind].length[symbol]);
                    put_number(writer, value, size);
                    zeros = 0;
                }
                if (zeros > 0) {
                    writer.put(ac[kind].code[0], ac[kind].length[0]);
                }
            }
        }
    }
    writer.put(0x7f, 7);
    writer.used = 0;
    writer.word(0xffd9);
    return writer.out;
}

std::vector<uint8_t> shrink_picture(const uint8_t* bgra, int width, int height, int most, int& out_width, int& out_height) {
    std::vector<uint8_t> rgb;
    out_width = out_height = 0;
    if (bgra == nullptr || width <= 0 || height <= 0 || most <= 0) {
        return rgb;
    }
    const int longest = std::max(width, height);
    out_width = longest <= most ? width : std::max(1, static_cast<int>(static_cast<int64_t>(width) * most / longest));
    out_height = longest <= most ? height : std::max(1, static_cast<int>(static_cast<int64_t>(height) * most / longest));
    rgb.resize(static_cast<size_t>(out_width) * out_height * 3);
    for (int y = 0; y < out_height; ++y) {
        const int y0 = static_cast<int>(static_cast<int64_t>(y) * height / out_height);
        const int y1 = std::max(y0 + 1, static_cast<int>(static_cast<int64_t>(y + 1) * height / out_height));
        for (int x = 0; x < out_width; ++x) {
            const int x0 = static_cast<int>(static_cast<int64_t>(x) * width / out_width);
            const int x1 = std::max(x0 + 1, static_cast<int>(static_cast<int64_t>(x + 1) * width / out_width));
            uint32_t sum[3] = {};
            for (int sy = y0; sy < y1; ++sy) {
                for (int sx = x0; sx < x1; ++sx) {
                    const uint8_t* from = bgra + (static_cast<size_t>(sy) * width + sx) * 4;
                    sum[0] += from[2];
                    sum[1] += from[1];
                    sum[2] += from[0];
                }
            }
            const uint32_t count = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
            for (int c = 0; c < 3; ++c) {
                rgb[(static_cast<size_t>(y) * out_width + x) * 3 + c] = static_cast<uint8_t>((sum[c] + count / 2) / count);
            }
        }
    }
    return rgb;
}

} // namespace blazium
