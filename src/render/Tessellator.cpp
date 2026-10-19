#include "Tessellator.h"

#include <algorithm>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "../../third_party/earcut/earcut.hpp"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace mapbox::util {
template <> struct nth<0, ideX::Vec2> {
    static double get(const ideX::Vec2& v) { return v.x; }
};
template <> struct nth<1, ideX::Vec2> {
    static double get(const ideX::Vec2& v) { return v.y; }
};
} // namespace mapbox::util

namespace ideX {

Tessellator::Tessellator() = default;
Tessellator::~Tessellator() = default;

namespace {

int ArcSteps(float angle, float radius, float tolerance) {
    angle = std::fabs(angle);
    float step = kPi * 0.5f;
    if (radius > tolerance) step = std::min(step, 2.0f * std::acos(1.0f - tolerance / radius));
    return Clamp(int(std::ceil(angle / std::max(step, 1e-3f))), 1, 64);
}

float SignedArea(const Vec2* p, u32 n) {
    float a = 0.0f;
    for (u32 i = 0, j = n - 1; i < n; j = i++) a += Vec2::Cross(p[j], p[i]);
    return a * 0.5f;
}

bool PointInPolygon(Vec2 pt, const Vec2* p, u32 n) {
    bool inside = false;
    for (u32 i = 0, j = n - 1; i < n; j = i++) {
        if ((p[i].y > pt.y) != (p[j].y > pt.y)) {
            float x = p[j].x + (pt.y - p[j].y) / (p[i].y - p[j].y) * (p[i].x - p[j].x);
            if (pt.x < x) inside = !inside;
        }
    }
    return inside;
}

// Convex and simple: every turn has the same sign and the turns add up to one revolution.
bool IsConvex(const Vec2* p, u32 n) {
    float sign = 0.0f, total = 0.0f;
    for (u32 i = 0; i < n; ++i) {
        Vec2 d0 = p[(i + 1) % n] - p[i];
        Vec2 d1 = p[(i + 2) % n] - p[(i + 1) % n];
        float cr = Vec2::Cross(d0, d1);
        float dt = Vec2::Dot(d0, d1);
        float scale = d0.Length() * d1.Length();
        if (std::fabs(cr) <= 1e-6f * scale) {
            if (dt < 0.0f) return false;  // spike back along the same line
            continue;
        }
        float s = cr > 0.0f ? 1.0f : -1.0f;
        if (sign == 0.0f) sign = s;
        else if (s != sign) return false;
        total += std::atan2(cr, dt);
    }
    return std::fabs(std::fabs(total) - kTau) < 0.1f;
}

// Offset direction of vertex `cur` for an outline whose edge normals point by `outSign` * Perp.
// Miter-scaled so that offsetting by `dist` moves both adjacent edges by `dist` (limited at spikes).
Vec2 OffsetDir(Vec2 prev, Vec2 cur, Vec2 next, float outSign) {
    Vec2 n0 = (cur - prev).Normalized().Perp() * outSign;
    Vec2 n1 = (next - cur).Normalized().Perp() * outSign;
    Vec2 dm = (n0 + n1) * 0.5f;
    float d2 = dm.LengthSq();
    if (d2 < 1e-6f) return n0;
    return dm * std::min(1.0f / d2, 16.0f);
}

} // namespace

// ---------------------------------------------------------------------------
// Input cleanup
// ---------------------------------------------------------------------------
void Tessellator::CleanContour(std::span<const Vec2> in, bool closed, std::vector<Vec2>& out, float eps) const {
    size_t begin = out.size();
    float eps2 = eps * eps;
    for (Vec2 p : in) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
        if (out.size() > begin && (p - out.back()).LengthSq() <= eps2) continue;
        out.push_back(p);
    }
    if (closed)
        while (out.size() > begin + 1 && (out.back() - out[begin]).LengthSq() <= eps2) out.pop_back();
}

// Appends the part of polyline `p` between arc lengths a and b (b may exceed the length of a
// closed polyline: extraction then wraps around its start).
static void ExtractRange(const Vec2* p, u32 n, bool closed, float a, float b, std::vector<Vec2>& out,
                         float eps) {
    u32 segs = closed ? n : n - 1;
    auto push = [&](Vec2 v) {
        if (out.empty() || (v - out.back()).LengthSq() > eps * eps) out.push_back(v);
    };
    if (segs == 0) {
        out.push_back(p[0]);
        return;
    }
    u32 maxIter = closed ? segs * 2 : segs;
    float s = 0.0f;
    bool started = false;
    for (u32 k = 0; k < maxIter; ++k) {
        Vec2 p0 = p[k % n], p1 = p[(k + 1) % n];
        float len = (p1 - p0).Length();
        float e = s + len;
        if (len > 0.0f && e >= a) {
            if (!started) {
                out.push_back(Lerp(p0, p1, Saturate((a - s) / len)));
                started = true;
            }
            if (e >= b) {
                push(Lerp(p0, p1, Saturate((b - s) / len)));
                return;
            }
            push(p1);
        }
        s = e;
    }
}

void Tessellator::BuildPieces(std::span<const TessContour> contours, const StrokeStyle& style, float eps) {
    clean_.clear();
    srcPieces_.clear();
    for (const TessContour& c : contours) {
        u32 begin = u32(clean_.size());
        CleanContour(c.points, c.closed, clean_, eps);
        u32 count = u32(clean_.size()) - begin;
        if (count == 0) continue;
        srcPieces_.push_back({begin, count, c.closed && count >= 3});
    }

    auto length = [&](const Piece& pc) {
        float len = 0.0f;
        u32 segs = pc.closed ? pc.count : pc.count - 1;
        for (u32 k = 0; k < segs; ++k)
            len += (clean_[pc.begin + (k + 1) % pc.count] - clean_[pc.begin + k]).Length();
        return len;
    };

    float ts = Saturate(style.trimStart), te = Saturate(style.trimEnd);
    bool trim = ts > 0.0f || te < 1.0f;
    float dashSum = 0.0f;
    std::array<float, 16> pattern{};
    u32 patternCount = 0;
    for (u32 i = 0; i < style.dashCount && i < style.dashes.size(); ++i) {
        pattern[patternCount++] = std::max(0.0f, style.dashes[i]);
        dashSum += pattern[patternCount - 1];
    }
    if (patternCount & 1u) {  // odd patterns repeat (SVG rule)
        for (u32 i = 0; i < patternCount; ++i) pattern[patternCount + i] = pattern[i];
        patternCount *= 2;
        dashSum *= 2.0f;
    }
    bool dash = patternCount >= 2 && dashSum > eps * 4.0f;

    piecePts_.clear();
    pieces_.clear();
    if (!trim && !dash) {
        piecePts_ = clean_;
        pieces_ = srcPieces_;
        return;
    }

    // Trim: fractions of the total length of all contours (start > end wraps around).
    std::vector<Vec2>& trimPts = dash ? trimPts_ : piecePts_;
    std::vector<Piece>& trimPieces = dash ? trimPieces_ : pieces_;
    trimPts.clear();
    trimPieces.clear();
    auto emitPiece = [](std::vector<Vec2>& pts, std::vector<Piece>& list, u32 begin, bool closed) {
        u32 count = u32(pts.size()) - begin;
        if (count >= 1) list.push_back({begin, count, closed});
    };
    if (trim) {
        float total = 0.0f;
        for (const Piece& pc : srcPieces_) total += length(pc);
        if (te == ts || total <= 0.0f) return;
        float s0 = ts * total, s1 = te * total;
        bool wrap = ts > te;
        float c0 = 0.0f;
        for (const Piece& pc : srcPieces_) {
            float len = length(pc);
            const Vec2* p = &clean_[pc.begin];
            if (wrap && srcPieces_.size() == 1 && pc.closed) {
                u32 begin = u32(trimPts.size());
                ExtractRange(p, pc.count, true, s0, s1 + len, trimPts, eps);
                emitPiece(trimPts, trimPieces, begin, false);
                break;
            }
            float ranges[2][2] = {{s0, s1}, {0.0f, 0.0f}};
            int rangeCount = 1;
            if (wrap) {
                ranges[0][1] = total;
                ranges[1][0] = 0.0f;
                ranges[1][1] = s1;
                rangeCount = 2;
            }
            for (int r = 0; r < rangeCount; ++r) {
                float a = std::max(ranges[r][0] - c0, 0.0f), b = std::min(ranges[r][1] - c0, len);
                if (b <= a) continue;
                u32 begin = u32(trimPts.size());
                if (a <= 0.0f && b >= len) {
                    trimPts.insert(trimPts.end(), p, p + pc.count);
                    emitPiece(trimPts, trimPieces, begin, pc.closed);
                } else {
                    ExtractRange(p, pc.count, pc.closed, a, b, trimPts, eps);
                    emitPiece(trimPts, trimPieces, begin, false);
                }
            }
            c0 += len;
        }
    } else {
        trimPts = clean_;
        trimPieces = srcPieces_;
    }
    if (!dash) return;

    // Dashes: the pattern restarts on every piece (SVG behaviour for subpaths).
    float phase = std::fmod(style.dashOffset, dashSum);
    if (phase < 0.0f) phase += dashSum;
    for (const Piece& pc : trimPieces) {
        const Vec2* p = &trimPts[pc.begin];
        float len = 0.0f;
        u32 segs = pc.closed ? pc.count : pc.count - 1;
        for (u32 k = 0; k < segs; ++k) len += (p[(k + 1) % pc.count] - p[k]).Length();
        u32 i = 0;
        float pos = phase;
        while (pos >= pattern[i] && pattern[i] < dashSum) {
            pos -= pattern[i];
            i = (i + 1) % patternCount;
        }
        float remaining = pattern[i] - pos;
        float s = 0.0f;
        int guard = 0;
        while (s <= len && guard++ < 100000) {
            float e = s + remaining;
            if ((i & 1u) == 0 && (s < len || remaining == 0.0f)) {  // no empty dash exactly at the end
                u32 begin = u32(piecePts_.size());
                ExtractRange(p, pc.count, pc.closed, s, std::min(e, len), piecePts_, eps);
                emitPiece(piecePts_, pieces_, begin, false);
            }
            s = e;
            i = (i + 1) % patternCount;
            remaining = pattern[i];
            if (s >= len) break;
        }
    }
}

// ---------------------------------------------------------------------------
// Strokes
// ---------------------------------------------------------------------------
void Tessellator::Stroke(std::span<const TessContour> contours, const StrokeStyle& style, float aa, float tolerance) {
    if (!(style.width > 0.0f) || !(aa > 0.0f)) return;
    BuildPieces(contours, style, aa * 1e-3f);
    for (const Piece& pc : pieces_) StrokePiece(&piecePts_[pc.begin], pc.count, pc.closed, style, aa, tolerance);
}

void Tessellator::Dot(Vec2 c, const StrokeStyle& s, float aa, float tolerance) {
    const float w = std::max(s.width, aa);
    const float ca = std::min(1.0f, s.width / aa);
    const float hc = w * 0.5f - aa * 0.5f, hf = w * 0.5f + aa * 0.5f;
    if (s.cap == LineCap::Round) {
        int k = std::max(8, ArcSteps(kTau, hf, tolerance));
        u32 center = V(c, ca);
        u32 base = u32(vertices.size());
        for (int j = 0; j < k; ++j) {
            Vec2 d = Vec2::FromAngle(kTau * float(j) / float(k));
            V(c + d * hc, ca);
            V(c + d * hf, 0.0f);
        }
        for (int j = 0; j < k; ++j) {
            u32 c0 = base + u32(j) * 2, c1 = base + u32((j + 1) % k) * 2;
            Tri(center, c0, c1);
            Quad(c0, c0 + 1, c1 + 1, c1);
        }
    } else if (s.cap == LineCap::Square) {
        const Vec2 corners[4] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        u32 base = u32(vertices.size());
        for (Vec2 k : corners) {
            V(c + k * hc, ca);
            V(c + k * hf, 0.0f);
        }
        Quad(base, base + 2, base + 4, base + 6);
        for (u32 j = 0; j < 4; ++j) {
            u32 c0 = base + j * 2, c1 = base + ((j + 1) % 4) * 2;
            Quad(c0, c0 + 1, c1 + 1, c1);
        }
    }
}

void Tessellator::StrokePiece(const Vec2* p, u32 n, bool closed, const StrokeStyle& s, float aa, float tolerance) {
    if (n == 0) return;
    if (n == 1) {
        if (!closed) Dot(p[0], s, aa, tolerance);
        return;
    }
    if (n == 2) closed = false;

    // Cross-section: fringe (alpha 0) at +-hf, core (alpha ca) at +-hc. The 50% coverage edge lies at
    // +-width/2; lines thinner than the fringe keep a fringe-wide profile and fade instead.
    const float w = std::max(s.width, aa);
    const float ca = std::min(1.0f, s.width / aa);
    const float hc = w * 0.5f - aa * 0.5f;
    const float hf = w * 0.5f + aa * 0.5f;
    const u32 segs = closed ? n : n - 1;

    // Slot order per cross-section: 0 = left fringe, 1 = left core, 2 = right core, 3 = right fringe.
    // "Left" is the +Perp(direction) side.
    segIdx_.assign(size_t(segs) * 8, 0);
    auto startSlots = [&](u32 seg) { return &segIdx_[size_t(seg) * 8]; };
    auto endSlots = [&](u32 seg) { return &segIdx_[size_t(seg) * 8 + 4]; };
    auto segDir = [&](u32 seg, float& len) {
        Vec2 d = p[(seg + 1) % n] - p[seg];
        len = d.Length();
        return len > 0.0f ? d / len : Vec2(1.0f, 0.0f);
    };

    auto join = [&](Vec2 P, Vec2 d0, float l0, Vec2 d1, float l1, u32* e, u32* st) {
        Vec2 n0 = d0.Perp(), n1 = d1.Perp();
        float cr = Vec2::Cross(d0, d1), dt = Vec2::Dot(d0, d1);
        if (std::fabs(cr) < 1e-5f && dt > 0.0f) {
            Vec2 nn = (n0 + n1).Normalized();
            e[0] = st[0] = V(P + nn * hf, 0.0f);
            e[1] = st[1] = V(P + nn * hc, ca);
            e[2] = st[2] = V(P - nn * hc, ca);
            e[3] = st[3] = V(P - nn * hf, 0.0f);
            return;
        }
        float theta = std::atan2(cr, dt);       // signed turn
        float si = theta >= 0.0f ? 1.0f : -1.0f;  // inner side: the side we turn towards
        float so = -si;
        float onePlusDot = 1.0f + dt;
        Vec2 m;  // miter offset for unit distance
        bool innerOk = false;
        if (onePlusDot > 1e-4f) {
            m = (n0 + n1) / onePlusDot;
            float tanHalf = std::fabs(cr) / onePlusDot;
            innerOk = hf * tanHalf <= std::min(l0, l1);
        }
        int innerF = si > 0.0f ? 0 : 3, innerC = si > 0.0f ? 1 : 2;
        int outerF = 3 - innerF, outerC = 3 - innerC;
        bool miter = s.join == LineJoin::Miter && onePlusDot > 1e-4f &&
                     2.0f / onePlusDot <= s.miterLimit * s.miterLimit;

        u32 pivot;
        if (innerOk) {
            // Inner offset lines meet: share the intersection, nothing overlaps.
            e[innerC] = st[innerC] = V(P + m * (si * hc), ca);
            e[innerF] = st[innerF] = V(P + m * (si * hf), 0.0f);
            pivot = e[innerC];
            if (miter) {
                e[outerC] = st[outerC] = V(P + m * (so * hc), ca);
                e[outerF] = st[outerF] = V(P + m * (so * hf), 0.0f);
                return;
            }
        } else {
            // Segments too short for the inner intersection: both ends stop at P (inner side overlaps).
            e[innerC] = V(P + n0 * (si * hc), ca);
            e[innerF] = V(P + n0 * (si * hf), 0.0f);
            st[innerC] = V(P + n1 * (si * hc), ca);
            st[innerF] = V(P + n1 * (si * hf), 0.0f);
            pivot = V(P, ca);
        }

        // Outer side: separate ends joined by a bevel, round or miter wedge fanned from the pivot.
        u32 ac = V(P + n0 * (so * hc), ca), af = V(P + n0 * (so * hf), 0.0f);
        u32 bc = V(P + n1 * (so * hc), ca), bf = V(P + n1 * (so * hf), 0.0f);
        e[outerC] = ac;
        e[outerF] = af;
        st[outerC] = bc;
        st[outerF] = bf;
        u32 prevC = ac, prevF = af;
        auto wedgeTo = [&](u32 c, u32 f) {
            Tri(pivot, prevC, c);
            Quad(prevC, prevF, f, c);
            prevC = c;
            prevF = f;
        };
        if (miter) {
            wedgeTo(V(P + m * (so * hc), ca), V(P + m * (so * hf), 0.0f));
        } else if (s.join == LineJoin::Round) {
            int k = ArcSteps(theta, hf, tolerance);
            Vec2 o0 = n0 * so;
            for (int j = 1; j < k; ++j) {
                Vec2 d = o0.Rotated(theta * float(j) / float(k));
                wedgeTo(V(P + d * hc, ca), V(P + d * hf, 0.0f));
            }
        }
        wedgeTo(bc, bf);
    };

    auto cap = [&](Vec2 P, Vec2 d, bool isStart, u32* slots) {
        Vec2 nn = d.Perp();
        Vec2 out = isStart ? -d : d;
        if (s.cap == LineCap::Round) {
            u32 center = V(P, ca);
            float sweep = isStart ? kPi : -kPi;  // +n -> out -> -n
            int k = std::max(4, ArcSteps(kPi, hf, tolerance));
            u32 prevC = V(P + nn * hc, ca), prevF = V(P + nn * hf, 0.0f);
            slots[0] = prevF;
            slots[1] = prevC;
            for (int j = 1; j <= k; ++j) {
                Vec2 dir = (j == k) ? -nn : nn.Rotated(sweep * float(j) / float(k));
                u32 c = V(P + dir * hc, ca), f = V(P + dir * hf, 0.0f);
                Tri(center, prevC, c);
                Quad(prevC, prevF, f, c);
                prevC = c;
                prevF = f;
            }
            slots[2] = prevC;
            slots[3] = prevF;
        } else {
            float ext = s.cap == LineCap::Square ? w * 0.5f : 0.0f;
            Vec2 base = P + out * ext;
            Vec2 cb = base - out * (aa * 0.5f), fb = base + out * (aa * 0.5f);
            slots[0] = V(fb + nn * hf, 0.0f);
            slots[1] = V(cb + nn * hc, ca);
            slots[2] = V(cb - nn * hc, ca);
            slots[3] = V(fb - nn * hf, 0.0f);
            Quad(slots[0], slots[1], slots[2], slots[3]);
        }
    };

    // Joins.
    u32 firstJoin = closed ? 0 : 1, lastJoin = closed ? n : n - 1;
    for (u32 v = firstJoin; v < lastJoin; ++v) {
        u32 segIn = v == 0 ? segs - 1 : v - 1;
        u32 segOut = v % segs;
        float l0, l1;
        Vec2 d0 = segDir(segIn, l0), d1 = segDir(segOut, l1);
        join(p[v], d0, l0, d1, l1, endSlots(segIn), startSlots(segOut));
    }
    // Caps.
    if (!closed) {
        float len;
        cap(p[0], segDir(0, len), true, startSlots(0));
        cap(p[n - 1], segDir(segs - 1, len), false, endSlots(segs - 1));
    }
    // Segment bodies.
    for (u32 seg = 0; seg < segs; ++seg) {
        const u32* a = startSlots(seg);
        const u32* b = endSlots(seg);
        Quad(a[0], a[1], b[1], b[0]);
        Quad(a[1], a[2], b[2], b[1]);
        Quad(a[2], a[3], b[3], b[2]);
    }
}

// ---------------------------------------------------------------------------
// Fills
// ---------------------------------------------------------------------------
void Tessellator::FillRingFringe(const Vec2* p, u32 n, float outSign, float aa, u32 coreBase) {
    // Fringe ring outside the outline, strip between the (already emitted) core ring and it.
    u32 fringeBase = u32(vertices.size());
    for (u32 i = 0; i < n; ++i) {
        Vec2 d = OffsetDir(p[(i + n - 1) % n], p[i], p[(i + 1) % n], outSign);
        V(p[i] + d * (aa * 0.5f), 0.0f);
    }
    for (u32 i = 0; i < n; ++i) {
        u32 j = (i + 1) % n;
        Quad(coreBase + i, fringeBase + i, fringeBase + j, coreBase + j);
    }
}

void Tessellator::FillConvex(const Vec2* p, u32 n, float aa) {
    float outSign = SignedArea(p, n) > 0.0f ? -1.0f : 1.0f;
    u32 coreBase = u32(vertices.size());
    for (u32 i = 0; i < n; ++i) {
        Vec2 d = OffsetDir(p[(i + n - 1) % n], p[i], p[(i + 1) % n], outSign);
        V(p[i] - d * (aa * 0.5f), 1.0f);
    }
    for (u32 i = 1; i + 1 < n; ++i) Tri(coreBase, coreBase + i, coreBase + i + 1);
    FillRingFringe(p, n, outSign, aa, coreBase);
}

// Edges are named by the index of their start point in clean_; edgeNext_ gives the end point.
bool Tessellator::FindCrossings() {
    edgeNext_.resize(clean_.size());
    edgeOrder_.clear();
    for (const Ring& r : rings_) {
        for (u32 i = 0; i < r.count; ++i) {
            edgeNext_[r.begin + i] = r.begin + (i + 1) % r.count;
            edgeOrder_.push_back(r.begin + i);
        }
    }
    auto minY = [&](u32 e) { return std::min(clean_[e].y, clean_[edgeNext_[e]].y); };
    std::sort(edgeOrder_.begin(), edgeOrder_.end(), [&](u32 a, u32 b) { return minY(a) < minY(b); });

    crossings_.clear();
    crossPts_.clear();
    for (size_t i = 0; i < edgeOrder_.size(); ++i) {
        u32 ei = edgeOrder_[i];
        Vec2 a = clean_[ei], b = clean_[edgeNext_[ei]];
        float maxY = std::max(a.y, b.y);
        float minX = std::min(a.x, b.x), maxX = std::max(a.x, b.x);
        for (size_t j = i + 1; j < edgeOrder_.size(); ++j) {
            u32 ej = edgeOrder_[j];
            if (minY(ej) > maxY) break;
            if (edgeNext_[ei] == ej || edgeNext_[ej] == ei) continue;  // neighbours share a point
            Vec2 c = clean_[ej], d = clean_[edgeNext_[ej]];
            if (std::max(c.x, d.x) < minX || std::min(c.x, d.x) > maxX) continue;
            // Proper crossings only: each edge has the other's end points strictly on opposite sides.
            float d1 = Vec2::Cross(b - a, c - a), d2 = Vec2::Cross(b - a, d - a);
            if (!((d1 > 0.0f && d2 < 0.0f) || (d1 < 0.0f && d2 > 0.0f))) continue;
            float d3 = Vec2::Cross(d - c, a - c), d4 = Vec2::Cross(d - c, b - c);
            if (!((d3 > 0.0f && d4 < 0.0f) || (d3 < 0.0f && d4 > 0.0f))) continue;
            float ta = d3 / (d3 - d4), tc = d1 / (d1 - d2);
            u32 point = u32(crossPts_.size());
            crossPts_.push_back(Lerp(a, b, ta));
            crossings_.push_back({ei, ta, point});
            crossings_.push_back({ej, tc, point});
        }
    }
    return !crossings_.empty();
}

// Winding number of non-crossing rings: the region just inside ring i has the winding of the region
// just outside plus the ring's own direction. A ring separates filled from empty space or is dropped.
void Tessellator::ClassifyNonZero() {
    for (size_t i = 0; i < rings_.size(); ++i) {
        Ring& r = rings_[i];
        Vec2 probe = clean_[r.begin];
        int outside = 0;
        for (size_t j = 0; j < rings_.size(); ++j) {
            const Ring& o = rings_[j];
            if (i != j && PointInPolygon(probe, &clean_[o.begin], o.count)) outside += o.area > 0.0f ? 1 : -1;
        }
        int inside = outside + (r.area > 0.0f ? 1 : -1);
        r.depth = (inside != 0) == (outside != 0) ? -1 : (inside != 0 ? 0 : 1);
    }
}

// Splits all edges at their crossings, keeps the pieces that separate filled from empty space (oriented
// with the filled side on the left, i.e. counter-clockwise outlines and clockwise holes in y-up terms)
// and links them into simple loops that replace the input rings.
void Tessellator::ResolveCrossings(FillRule rule) {
    const u32 n = u32(clean_.size());
    // Crossings closer than a hair are the same point (three or more edges through one spot).
    float mergeEps = 1e-5f;
    for (const Ring& r : rings_) mergeEps = std::max(mergeEps, std::sqrt(std::fabs(r.area)) * 1e-6f);
    std::vector<u32>& remap = remap_;
    remap.resize(crossPts_.size());
    for (u32 i = 0; i < crossPts_.size(); ++i) {
        remap[i] = i;
        for (u32 j = 0; j < i; ++j) {
            if (remap[j] == j && (crossPts_[i] - crossPts_[j]).LengthSq() <= mergeEps * mergeEps) {
                remap[i] = j;
                break;
            }
        }
    }
    std::sort(crossings_.begin(), crossings_.end(),
              [](const Crossing& a, const Crossing& b) { return a.edge != b.edge ? a.edge < b.edge : a.t < b.t; });

    auto pos = [&](u32 id) { return id < n ? clean_[id] : crossPts_[id - n]; };
    subEdges_.clear();
    size_t ci = 0;
    for (u32 e = 0; e < n; ++e) {
        u32 from = e;
        for (; ci < crossings_.size() && crossings_[ci].edge == e; ++ci) {
            u32 to = n + remap[crossings_[ci].point];
            if (to != from) subEdges_.push_back({from, to, e});
            from = to;
        }
        if (edgeNext_[e] != from) subEdges_.push_back({from, edgeNext_[e], e});
    }

    // Winding on both sides of each piece, from a ray through its midpoint (horizontal for steep pieces,
    // vertical for flat ones). The piece itself is skipped: it separates the two sides.
    auto filled = [rule](int w) { return rule == FillRule::EvenOdd ? (w & 1) != 0 : w != 0; };
    size_t kept = 0;
    for (const SubEdge& s : subEdges_) {
        Vec2 a = pos(s.from), b = pos(s.to), m = (a + b) * 0.5f, dir = b - a;
        bool horizontal = std::fabs(dir.y) >= std::fabs(dir.x);
        int w = 0;
        for (u32 e = 0; e < n; ++e) {
            if (e == s.edge) continue;
            Vec2 p = clean_[e], q = clean_[edgeNext_[e]];
            if (horizontal) {
                if ((p.y > m.y) != (q.y > m.y) && p.x + (m.y - p.y) / (q.y - p.y) * (q.x - p.x) > m.x)
                    w += q.y > p.y ? 1 : -1;
            } else {
                if ((p.x > m.x) != (q.x > m.x) && p.y + (m.x - p.x) / (q.x - p.x) * (q.y - p.y) > m.y)
                    w += q.x < p.x ? 1 : -1;
            }
        }
        int own = horizontal ? (dir.y > 0.0f ? 1 : -1) : (dir.x < 0.0f ? 1 : -1);
        bool before = filled(w + own), after = filled(w);  // before / after the piece along the ray
        if (before == after) continue;
        Vec2 ray = horizontal ? Vec2(1.0f, 0.0f) : Vec2(0.0f, 1.0f);
        Vec2 fillSide = before ? -ray : ray;
        SubEdge k = s;
        if (Vec2::Cross(dir, fillSide) < 0.0f) std::swap(k.from, k.to);
        subEdges_[kept++] = k;
    }
    subEdges_.resize(kept);

    // Outgoing pieces per vertex.
    const u32 vertexCount = n + u32(crossPts_.size());
    outStart_.assign(vertexCount + 1, 0);
    for (const SubEdge& s : subEdges_) ++outStart_[s.from + 1];
    for (u32 v = 0; v < vertexCount; ++v) outStart_[v + 1] += outStart_[v];
    outList_.resize(subEdges_.size());
    {
        std::vector<u32>& fillPos = fillPos_;
        fillPos.assign(outStart_.begin(), outStart_.end() - 1);
        for (u32 i = 0; i < subEdges_.size(); ++i) outList_[fillPos[subEdges_[i].from]++] = i;
    }

    // Trace loops: at every vertex take the sharpest left turn, which keeps to the boundary of one
    // filled face (two regions touching at a point become two loops).
    used_.assign(subEdges_.size(), 0);
    loopPts_.clear();
    std::vector<Ring>& loops = loops_;
    loops.clear();
    for (u32 first = 0; first < subEdges_.size(); ++first) {
        if (used_[first]) continue;
        used_[first] = 1;
        u32 begin = u32(loopPts_.size());
        loopPts_.push_back(pos(subEdges_[first].from));
        u32 cur = first;
        bool closed = false;
        for (size_t guard = 0; guard <= subEdges_.size(); ++guard) {
            const SubEdge& c = subEdges_[cur];
            Vec2 din = pos(c.to) - pos(c.from);
            u32 best = ~0u;
            float bestTurn = -10.0f;
            for (u32 k = outStart_[c.to]; k < outStart_[c.to + 1]; ++k) {
                u32 o = outList_[k];
                if (used_[o] && o != first) continue;
                Vec2 dout = pos(subEdges_[o].to) - pos(subEdges_[o].from);
                float turn = std::atan2(Vec2::Cross(din, dout), Vec2::Dot(din, dout));
                if (turn > bestTurn) {
                    bestTurn = turn;
                    best = o;
                }
            }
            if (best == ~0u) break;
            if (best == first) {
                closed = true;
                break;
            }
            used_[best] = 1;
            loopPts_.push_back(pos(subEdges_[best].from));
            cur = best;
        }
        u32 count = u32(loopPts_.size()) - begin;
        float area = count >= 3 ? SignedArea(&loopPts_[begin], count) : 0.0f;
        if (!closed || std::fabs(area) < 1e-12f) {
            loopPts_.resize(begin);
            continue;
        }
        loops.push_back({begin, count, area > 0.0f ? 0 : 1, -1, area});
    }
    clean_.swap(loopPts_);
    rings_.swap(loops);
}

// Parent of each hole: the smallest outline containing a point just outside the hole.
void Tessellator::AssignHoles() {
    for (Ring& r : rings_) {
        if (r.depth != 1) continue;
        const Vec2* p = &clean_[r.begin];
        u32 longest = 0;
        float bestLen = -1.0f;
        for (u32 i = 0; i < r.count; ++i) {
            float l = (p[(i + 1) % r.count] - p[i]).LengthSq();
            if (l > bestLen) {
                bestLen = l;
                longest = i;
            }
        }
        Vec2 a = p[longest], b = p[(longest + 1) % r.count];
        Vec2 outward = (b - a).Normalized().Perp() * (r.area > 0.0f ? -1.0f : 1.0f);
        Vec2 probe = (a + b) * 0.5f + outward * (std::sqrt(bestLen) * 1e-3f);
        float bestArea = 0.0f;
        for (size_t j = 0; j < rings_.size(); ++j) {
            const Ring& o = rings_[j];
            if (o.depth != 0 || !PointInPolygon(probe, &clean_[o.begin], o.count)) continue;
            if (r.parent < 0 || std::fabs(o.area) < bestArea) {
                r.parent = int(j);
                bestArea = std::fabs(o.area);
            }
        }
        if (r.parent < 0) r.depth = -1;
    }
}

void Tessellator::Fill(std::span<const TessContour> contours, float aa, FillRule rule) {
    if (!(aa > 0.0f)) return;
    clean_.clear();
    rings_.clear();
    for (const TessContour& c : contours) {
        u32 begin = u32(clean_.size());
        CleanContour(c.points, true, clean_, aa * 1e-3f);
        u32 count = u32(clean_.size()) - begin;
        if (count < 3) {
            clean_.resize(begin);
            continue;
        }
        // Degenerate when all points are collinear. The signed area alone is not enough: the lobes of a
        // self-crossing contour (bow tie) can cancel out.
        float area = SignedArea(&clean_[begin], count), spread = 0.0f;
        for (u32 i = begin + 1; i + 1 < begin + count; ++i)
            spread += std::fabs(Vec2::Cross(clean_[i] - clean_[begin], clean_[i + 1] - clean_[begin]));
        if (spread * 0.5f < 1e-12f) {
            clean_.resize(begin);
            continue;
        }
        rings_.push_back({begin, count, 0, -1, area});
    }
    if (rings_.empty()) return;

    if (rings_.size() == 1 && IsConvex(&clean_[rings_[0].begin], rings_[0].count)) {
        FillConvex(&clean_[rings_[0].begin], rings_[0].count, aa);
        return;
    }

    if (FindCrossings()) {
        ResolveCrossings(rule);
        AssignHoles();
    } else if (rule == FillRule::NonZero) {
        ClassifyNonZero();
        AssignHoles();
    } else {
        // Even-odd classification: depth = number of other contours containing this one.
        for (size_t i = 0; i < rings_.size(); ++i) {
            Vec2 probe = clean_[rings_[i].begin];
            for (size_t j = 0; j < rings_.size(); ++j) {
                if (i == j) continue;
                if (PointInPolygon(probe, &clean_[rings_[j].begin], rings_[j].count)) ++rings_[i].depth;
            }
        }
        for (size_t i = 0; i < rings_.size(); ++i) {
            Ring& r = rings_[i];
            if ((r.depth & 1) == 0) continue;
            float bestArea = 0.0f;
            Vec2 probe = clean_[r.begin];
            for (size_t j = 0; j < rings_.size(); ++j) {
                const Ring& o = rings_[j];
                if (i == j || o.depth != r.depth - 1) continue;
                if (!PointInPolygon(probe, &clean_[o.begin], o.count)) continue;
                if (r.parent < 0 || std::fabs(o.area) < bestArea) {
                    r.parent = int(j);
                    bestArea = std::fabs(o.area);
                }
            }
        }
    }

    if (!earcut_) earcut_ = std::make_unique<mapbox::detail::Earcut<u32>>();
    mapbox::detail::Earcut<u32>& earcut = *earcut_;
    for (size_t oi = 0; oi < rings_.size(); ++oi) {
        const Ring& outer = rings_[oi];
        if (outer.depth < 0 || (outer.depth & 1)) continue;
        polygon_.clear();
        polygon_.emplace_back(&clean_[outer.begin], outer.count);
        for (const Ring& h : rings_)
            if (h.parent == int(oi)) polygon_.emplace_back(&clean_[h.begin], h.count);

        earcut(polygon_);
        if (earcut.indices.empty()) continue;

        // Core vertices of all rings (inset by half a fringe), in earcut's index order.
        u32 coreBase = u32(vertices.size());
        for (size_t k = 0; k < polygon_.size(); ++k) {
            std::span<const Vec2> ring = polygon_[k];
            u32 n = u32(ring.size());
            float outSign = SignedArea(ring.data(), n) > 0.0f ? -1.0f : 1.0f;
            if (k > 0) outSign = -outSign;  // holes: the filled side is outside the ring
            for (u32 i = 0; i < n; ++i) {
                Vec2 d = OffsetDir(ring[(i + n - 1) % n], ring[i], ring[(i + 1) % n], outSign);
                V(ring[i] - d * (aa * 0.5f), 1.0f);
            }
        }
        for (u32 idx : earcut.indices) indices.push_back(coreBase + idx);
        u32 ringBase = coreBase;
        for (size_t k = 0; k < polygon_.size(); ++k) {
            std::span<const Vec2> ring = polygon_[k];
            u32 n = u32(ring.size());
            float outSign = SignedArea(ring.data(), n) > 0.0f ? -1.0f : 1.0f;
            if (k > 0) outSign = -outSign;
            FillRingFringe(ring.data(), n, outSign, aa, ringBase);
            ringBase += n;
        }
    }
}

} // namespace ideX
