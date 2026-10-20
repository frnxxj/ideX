#include "Bidi.h"

#include "../../third_party/harfbuzz/src/hb.h"

#include <algorithm>
#include <vector>

namespace ideX::bidi {

namespace {

struct BidiScratch {
    std::vector<Class> types;
    std::vector<u32> indices;  // code points that take part in resolution (X9: boundary neutrals removed)
};
BidiScratch& GetBidiScratch() {
    static thread_local BidiScratch s;
    return s;
}

bool In(u32 cp, u32 lo, u32 hi) { return cp >= lo && cp <= hi; }

bool IsHebrewLikeRange(u32 cp) {
    return In(cp, 0x0590, 0x05FF) || In(cp, 0x07C0, 0x085F) || In(cp, 0xFB1D, 0xFB4F) || In(cp, 0x10800, 0x10FFF) ||
           In(cp, 0x1E800, 0x1EDFF) || In(cp, 0x1EF00, 0x1EFFF);
}

bool IsArabicLikeRange(u32 cp) {
    return In(cp, 0x0600, 0x07BF) || In(cp, 0x0860, 0x08FF) || In(cp, 0xFB50, 0xFDFF) || In(cp, 0xFE70, 0xFEFE) ||
           In(cp, 0x1EE00, 0x1EEFF);
}

bool IsStrong(Class c) { return c == Class::L || c == Class::R || c == Class::AL; }
bool IsNeutral(Class c) { return c == Class::B || c == Class::S || c == Class::WS || c == Class::ON; }

} // namespace

bool IsRtlCodepoint(u32 cp) {
    return IsHebrewLikeRange(cp) || IsArabicLikeRange(cp) || cp == 0x200F || cp == 0x061C || cp == 0x202B ||
           cp == 0x202E || cp == 0x2067;
}

Class ClassOf(u32 cp) {
    // Separators, whitespace and controls.
    if (cp == '\n' || cp == '\r' || In(cp, 0x1C, 0x1E) || cp == 0x85 || cp == 0x2029) return Class::B;
    if (cp == '\t' || cp == 0x0B || cp == 0x1F) return Class::S;
    if (cp == ' ' || cp == 0x0C || cp == 0x1680 || In(cp, 0x2000, 0x200A) || cp == 0x2028 || cp == 0x205F ||
        cp == 0x3000)
        return Class::WS;
    if (cp == 0x200E) return Class::L;   // LRM
    if (cp == 0x200F) return Class::R;   // RLM
    if (cp == 0x061C) return Class::AL;  // ALM
    if (cp < 0x20 || In(cp, 0x7F, 0x9F) || cp == 0xAD || In(cp, 0x200B, 0x200D) || In(cp, 0x202A, 0x202E) ||
        In(cp, 0x2060, 0x206F) || cp == 0xFEFF)
        return Class::BN;  // includes the explicit embedding / isolate controls, which are not implemented

    if (cp < 0x80) {
        if (In(cp, '0', '9')) return Class::EN;
        if (cp == '+' || cp == '-') return Class::ES;
        if (cp == '#' || cp == '$' || cp == '%') return Class::ET;
        if (cp == ',' || cp == '.' || cp == '/' || cp == ':') return Class::CS;
        if (In(cp, 'A', 'Z') || In(cp, 'a', 'z')) return Class::L;
        return Class::ON;
    }
    switch (cp) {
    case 0xA0: case 0x202F: case 0x2044: case 0xFE50: case 0xFE52: case 0xFE55: case 0xFF0C: case 0xFF0E:
    case 0xFF0F: case 0xFF1A: case 0x060C:
        return Class::CS;
    case 0xB2: case 0xB3: case 0xB9:
        return Class::EN;
    case 0xB0: case 0xB1: case 0x212E: case 0x2213: case 0xFE5F: case 0xFE69: case 0xFE6A:
        return Class::ET;
    case 0x2212: case 0x207A: case 0x207B: case 0x208A: case 0x208B: case 0xFB29: case 0xFE62: case 0xFE63:
    case 0xFF0B: case 0xFF0D:
        return Class::ES;
    case 0x066B: case 0x066C: case 0x06DD: case 0x08E2:
        return Class::AN;
    default:
        break;
    }
    if (In(cp, 0x0660, 0x0669) || In(cp, 0x0600, 0x0605)) return Class::AN;  // Arabic-Indic digits, number signs
    if (In(cp, 0x06F0, 0x06F9) || In(cp, 0x2070, 0x2079) || In(cp, 0x2080, 0x2089) || In(cp, 0xFF10, 0xFF19) ||
        In(cp, 0x1D7CE, 0x1D7FF))
        return Class::EN;
    if (In(cp, 0x2030, 0x2034) || In(cp, 0xFF03, 0xFF05)) return Class::ET;

    const hb_unicode_general_category_t gc = hb_unicode_general_category(hb_unicode_funcs_get_default(), cp);
    if (gc == HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK || gc == HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK)
        return Class::NSM;
    if (IsHebrewLikeRange(cp)) return Class::R;
    if (IsArabicLikeRange(cp)) return Class::AL;
    switch (gc) {
    case HB_UNICODE_GENERAL_CATEGORY_UPPERCASE_LETTER:
    case HB_UNICODE_GENERAL_CATEGORY_LOWERCASE_LETTER:
    case HB_UNICODE_GENERAL_CATEGORY_TITLECASE_LETTER:
    case HB_UNICODE_GENERAL_CATEGORY_MODIFIER_LETTER:
    case HB_UNICODE_GENERAL_CATEGORY_OTHER_LETTER:
    case HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_DECIMAL_NUMBER:  // non-European digits (Devanagari, Thai, ...)
    case HB_UNICODE_GENERAL_CATEGORY_LETTER_NUMBER:
    case HB_UNICODE_GENERAL_CATEGORY_PRIVATE_USE:
    case HB_UNICODE_GENERAL_CATEGORY_UNASSIGNED:
        return Class::L;
    case HB_UNICODE_GENERAL_CATEGORY_CURRENCY_SYMBOL:
        return Class::ET;
    default:
        return Class::ON;
    }
}

u8 ResolveLevels(std::span<const u32> cps, std::span<u8> levels) {
    const size_t n = cps.size();
    BidiScratch& s = GetBidiScratch();
    std::vector<Class>& t = s.types;
    t.resize(n);
    for (size_t i = 0; i < n; ++i) t[i] = ClassOf(cps[i]);

    // P2, P3: the first strong character decides the paragraph direction.
    u8 para = 0;
    for (size_t i = 0; i < n; ++i) {
        if (t[i] == Class::L) break;
        if (t[i] == Class::R || t[i] == Class::AL) {
            para = 1;
            break;
        }
    }
    const Class e = para ? Class::R : Class::L;  // embedding direction, also sos / eos

    // X9: boundary neutrals do not take part in the resolution.
    std::vector<u32>& idx = s.indices;
    idx.clear();
    for (size_t i = 0; i < n; ++i)
        if (t[i] != Class::BN) idx.push_back(u32(i));
    const size_t m = idx.size();
    auto T = [&](size_t k) -> Class& { return t[idx[k]]; };

    // W1: NSM takes the type of the previous character.
    for (size_t k = 0; k < m; ++k)
        if (T(k) == Class::NSM) T(k) = k ? T(k - 1) : e;
    // W2: EN after AL becomes AN. W3: AL becomes R.
    Class lastStrong = e;
    for (size_t k = 0; k < m; ++k) {
        Class& c = T(k);
        if (IsStrong(c)) lastStrong = c;
        else if (c == Class::EN && lastStrong == Class::AL) c = Class::AN;
    }
    for (size_t k = 0; k < m; ++k)
        if (T(k) == Class::AL) T(k) = Class::R;
    // W4: a single separator between two numbers of the same kind joins them.
    for (size_t k = 1; k + 1 < m; ++k) {
        const Class prev = T(k - 1), next = T(k + 1);
        if (T(k) == Class::ES && prev == Class::EN && next == Class::EN) T(k) = Class::EN;
        else if (T(k) == Class::CS && prev == next && (prev == Class::EN || prev == Class::AN)) T(k) = prev;
    }
    // W5: terminators next to European numbers become European numbers.
    for (size_t k = 0; k < m;) {
        if (T(k) != Class::ET) {
            ++k;
            continue;
        }
        size_t end = k;
        while (end < m && T(end) == Class::ET) ++end;
        const bool en = (k > 0 && T(k - 1) == Class::EN) || (end < m && T(end) == Class::EN);
        if (en)
            for (size_t j = k; j < end; ++j) T(j) = Class::EN;
        k = end;
    }
    // W6: remaining separators and terminators are neutral.
    for (size_t k = 0; k < m; ++k)
        if (T(k) == Class::ES || T(k) == Class::ET || T(k) == Class::CS) T(k) = Class::ON;
    // W7: European numbers in left-to-right context are L.
    lastStrong = e;
    for (size_t k = 0; k < m; ++k) {
        Class& c = T(k);
        if (c == Class::L || c == Class::R) lastStrong = c;
        else if (c == Class::EN && lastStrong == Class::L) c = Class::L;
    }
    // N1, N2: neutrals between characters of the same direction take it, others the embedding direction.
    auto dirOf = [](Class c) { return c == Class::L ? Class::L : Class::R; };  // EN / AN count as R
    for (size_t k = 0; k < m;) {
        if (!IsNeutral(T(k))) {
            ++k;
            continue;
        }
        size_t end = k;
        while (end < m && IsNeutral(T(end))) ++end;
        const Class before = k > 0 ? dirOf(T(k - 1)) : e;
        const Class after = end < m ? dirOf(T(end)) : e;
        const Class resolved = before == after ? before : e;
        for (size_t j = k; j < end; ++j) T(j) = resolved;
        k = end;
    }
    // I1, I2: implicit levels.
    for (size_t i = 0; i < n; ++i) levels[i] = para;
    for (size_t k = 0; k < m; ++k) {
        const Class c = T(k);
        u8 level = para;
        if ((para & 1) == 0) {
            if (c == Class::R) level += 1;
            else if (c == Class::AN || c == Class::EN) level += 2;
        } else if (c == Class::L || c == Class::EN || c == Class::AN) {
            level += 1;
        }
        levels[idx[k]] = level;
    }
    // Removed characters take the level of the preceding character; separators reset (L1).
    for (size_t i = 0; i < n; ++i) {
        const Class original = ClassOf(cps[i]);
        if (original == Class::BN) levels[i] = i ? levels[i - 1] : para;
        if (original == Class::S || original == Class::B) levels[i] = para;
    }
    return para;
}

void ResetLineWhitespace(std::span<const u32> cps, std::span<u8> levels, size_t begin, size_t end, u8 para) {
    auto isWhite = [](Class c) { return c == Class::WS || c == Class::BN; };
    // Whitespace before a segment separator, and at the end of the line.
    size_t i = end;
    while (i > begin && isWhite(ClassOf(cps[i - 1]))) levels[--i] = para;
    for (size_t k = begin; k < end; ++k) {
        const Class c = ClassOf(cps[k]);
        if (c != Class::S && c != Class::B) continue;
        levels[k] = para;
        for (size_t j = k; j > begin && isWhite(ClassOf(cps[j - 1])); --j) levels[j - 1] = para;
    }
}

void ReorderRuns(std::span<const u8> runLevels, std::span<u32> order) {
    const size_t n = runLevels.size();
    u8 maxLevel = 0, minOdd = 255;
    for (size_t i = 0; i < n; ++i) {
        order[i] = u32(i);
        maxLevel = std::max(maxLevel, runLevels[i]);
        if (runLevels[i] & 1) minOdd = std::min(minOdd, runLevels[i]);
    }
    if (minOdd == 255) return;  // all left-to-right
    // From the highest level down to the lowest odd one, reverse every sequence at that level or higher.
    for (int level = maxLevel; level >= minOdd; --level) {
        for (size_t k = 0; k < n;) {
            if (runLevels[order[k]] < level) {
                ++k;
                continue;
            }
            size_t end = k;
            while (end < n && runLevels[order[end]] >= level) ++end;
            std::reverse(order.begin() + ptrdiff_t(k), order.begin() + ptrdiff_t(end));
            k = end;
        }
    }
}

} // namespace ideX::bidi
