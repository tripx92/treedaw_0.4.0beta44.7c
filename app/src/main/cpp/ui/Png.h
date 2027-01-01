// Запись PNG без сжатия (stored deflate) - для снимков экранов в тестах и отладки.
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "Raster.h"
namespace tdui {
inline uint32_t crc32_(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu) {
    static uint32_t T[256]; static bool init = false;
    if (!init) { for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = (k & 1) ? 0xEDB88320u ^ (k >> 1) : k >> 1; T[i] = k; } init = true; }
    for (size_t i = 0; i < n; i++) c = T[(c ^ d[i]) & 255] ^ (c >> 8); return c;
}
inline bool writePng(const std::string& path, const Bitmap& bm) {
    std::vector<uint8_t> raw; raw.reserve((size_t)(bm.w * 4 + 1) * bm.h);
    for (int y = 0; y < bm.h; y++) { raw.push_back(0); for (int x = 0; x < bm.w; x++) { const Color c = bm.get(x, y); raw.push_back(c.r); raw.push_back(c.g); raw.push_back(c.b); raw.push_back(c.a); } }
    std::vector<uint8_t> z{0x78, 0x01}; size_t pos = 0; uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    while (pos < raw.size()) {
        const size_t n = std::min<size_t>(65535, raw.size() - pos); const bool last = pos + n >= raw.size();
        z.push_back(last ? 1 : 0); z.push_back(n & 255); z.push_back(n >> 8); z.push_back(~n & 255); z.push_back((~n >> 8) & 255);
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n); pos += n;
    }
    const uint32_t ad = (b << 16) | a; for (int i = 3; i >= 0; i--) z.push_back((ad >> (8 * i)) & 255);
    FILE* f = fopen(path.c_str(), "wb"); if (!f) return false;
    auto be32 = [&](std::vector<uint8_t>& o, uint32_t v) { for (int i = 3; i >= 0; i--) o.push_back((v >> (8 * i)) & 255); };
    auto chunk = [&](const char* t, const std::vector<uint8_t>& d) {
        std::vector<uint8_t> o; be32(o, (uint32_t)d.size()); std::vector<uint8_t> td(t, t + 4); td.insert(td.end(), d.begin(), d.end());
        o.insert(o.end(), td.begin(), td.end()); be32(o, ~crc32_(td.data(), td.size())); fwrite(o.data(), 1, o.size(), f);
    };
    const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; fwrite(sig, 1, 8, f);
    std::vector<uint8_t> ih; be32(ih, bm.w); be32(ih, bm.h); ih.push_back(8); ih.push_back(6); ih.push_back(0); ih.push_back(0); ih.push_back(0);
    chunk("IHDR", ih); chunk("IDAT", z); chunk("IEND", {}); fclose(f); return true;
}
}  // namespace tdui
