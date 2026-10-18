#include "ideX/core/Input.h"

namespace ideX::utf8 {

u32 Decode(std::string_view s, size_t& i) {
    auto byte = [&](size_t k) { return u32(u8(s[k])); };
    u32 c = byte(i);
    if (c < 0x80) { i += 1; return c; }
    int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : -1;
    if (extra < 0 || i + size_t(extra) >= s.size()) { i += 1; return 0xFFFD; }
    u32 cp = c & (0x3F >> extra);
    for (int k = 1; k <= extra; ++k) {
        u32 cc = byte(i + k);
        if ((cc & 0xC0) != 0x80) { i += 1; return 0xFFFD; }
        cp = (cp << 6) | (cc & 0x3F);
    }
    i += size_t(extra) + 1;
    return cp;
}

void Append(std::string& out, u32 cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

size_t Prev(std::string_view s, size_t i) {
    if (i == 0) return 0;
    --i;
    while (i > 0 && (u8(s[i]) & 0xC0) == 0x80) --i;
    return i;
}

size_t Next(std::string_view s, size_t i) {
    if (i >= s.size()) return s.size();
    ++i;
    while (i < s.size() && (u8(s[i]) & 0xC0) == 0x80) ++i;
    return i;
}

} // namespace ideX::utf8
