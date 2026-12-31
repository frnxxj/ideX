#pragma once

#include "ideX/core/Input.h"
#include <algorithm>
#include <iterator>

namespace ideX::grapheme {

// Unicode 17 extended grapheme boundaries (UAX #29). Offsets are UTF-8 byte positions.
enum class Kind : u8 { Other, CR, LF, Control, Extend, ZWJ, RI, Prepend, SpacingMark, L, V, T, LV, LVT };
enum class Indic : u8 { Other, Consonant, Linker, Extend };
struct Properties {
    u8 bits;
    Kind kind() const { return Kind(bits & 15); }
    Indic indic() const { return Indic((bits >> 4) & 3); }
    bool pictograph() const { return (bits & 64) != 0; }
};

inline Properties At(std::string_view s, size_t i) {
    const u32 cp = utf8::Decode(s, i);
    if (cp >= 32 && cp < 127) return {0};
    if (cp >= 0xAC00 && cp <= 0xD7A3) return {u8((cp - 0xAC00) % 28 ? Kind::LVT : Kind::LV)};
    struct Range { u32 first, last; u8 bits; };
    static constexpr Range ranges[] = {
#include "GraphemeData.inl"
    };
    auto r = std::lower_bound(std::begin(ranges), std::end(ranges), cp,
                              [](const Range& range, u32 c) { return range.last < c; });
    return {r != std::end(ranges) && r->first <= cp ? r->bits : u8(0)};
}

inline bool Boundary(std::string_view s, size_t i) {
    if (!i || i >= s.size()) return true;
    size_t before = utf8::Prev(s, i);
    const auto left = At(s, before), right = At(s, i);
    const Kind a = left.kind(), b = right.kind();
    if (a == Kind::CR && b == Kind::LF) return false;
    auto control = [](Kind k) { return k == Kind::CR || k == Kind::LF || k == Kind::Control; };
    if (control(a) || control(b)) return true;
    if (a == Kind::L && (b == Kind::L || b == Kind::V || b == Kind::LV || b == Kind::LVT)) return false;
    if ((a == Kind::LV || a == Kind::V) && (b == Kind::V || b == Kind::T)) return false;
    if ((a == Kind::LVT || a == Kind::T) && b == Kind::T) return false;
    if (b == Kind::Extend || b == Kind::ZWJ || b == Kind::SpacingMark || a == Kind::Prepend) return false;

    // GB9c: a consonant sequence containing at least one linker.
    if (right.indic() == Indic::Consonant) {
        bool linker = false;
        for (size_t j = i; j;) {
            j = utf8::Prev(s, j);
            Indic k = At(s, j).indic();
            if (k == Indic::Linker) linker = true;
            else if (k != Indic::Extend) return !linker || k != Indic::Consonant;
        }
    }
    // GB11: pictograph + optional marks + ZWJ + pictograph.
    if (a == Kind::ZWJ && right.pictograph()) {
        while (before) {
            before = utf8::Prev(s, before);
            auto p = At(s, before);
            if (p.kind() != Kind::Extend) return !p.pictograph();
        }
    }
    // GB12/13: pair regional indicators from the start of the run.
    if (a == Kind::RI && b == Kind::RI) {
        bool paired = false;
        while (before) {
            before = utf8::Prev(s, before);
            if (At(s, before).kind() != Kind::RI) break;
            paired = !paired;
        }
        return paired;
    }
    return true;
}

inline size_t Floor(std::string_view s, size_t i) {
    while (!Boundary(s, i)) i = utf8::Prev(s, i);
    return i;
}

inline size_t Prev(std::string_view s, size_t i) { return Floor(s, utf8::Prev(s, i)); }

inline size_t Next(std::string_view s, size_t i) {
    do { i = utf8::Next(s, i); } while (!Boundary(s, i));
    return i;
}

} // namespace ideX::grapheme
