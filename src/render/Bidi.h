#pragma once

#include "ideX/core/Base.h"

#include <span>

// ---------------------------------------------------------------------------
// Bidirectional text (Unicode Bidirectional Algorithm, UAX #9), a compact implementation for UI text.
//
// Implemented: paragraph level from the first strong character (P2, P3; LTR when there is none),
// weak type resolution W1-W7, neutrals N1-N2, implicit levels I1-I2, per-line whitespace reset L1
// and visual reordering L2. Mirroring of brackets in RTL runs (L4) is done by HarfBuzz.
// Not implemented: explicit embeddings / overrides / isolates (X1-X10: LRE, RLE, LRO, RLO, PDF, LRI,
// RLI, FSI, PDI are ignored like boundary neutrals) and bracket pairs (N0). Bidi classes come from a
// compact range table plus Unicode general categories rather than the full UCD table: exact for
// Latin, Cyrillic, Greek, Hebrew, Arabic, digits and common punctuation.
// ---------------------------------------------------------------------------
namespace ideX::bidi {

enum class Class : u8 { L, R, AL, EN, ES, ET, AN, CS, NSM, BN, B, S, WS, ON };

Class ClassOf(u32 cp);

// True when `cp` can only appear in right-to-left text (fast path: text without any is all LTR).
bool IsRtlCodepoint(u32 cp);

// Resolves the embedding level of every code point of one paragraph. Returns the paragraph level
// (0 = LTR, 1 = RTL). `levels` must have cps.size() entries.
u8 ResolveLevels(std::span<const u32> cps, std::span<u8> levels);

// L1 for the line made of cps[begin, end): trailing whitespace and segment separators go back to the
// paragraph level.
void ResetLineWhitespace(std::span<const u32> cps, std::span<u8> levels, size_t begin, size_t end, u8 paragraphLevel);

// L2: visual order of `count` runs with the given levels (logical order in, `order[i]` = logical index
// of the i-th run from the left).
void ReorderRuns(std::span<const u8> runLevels, std::span<u32> order);

} // namespace ideX::bidi
