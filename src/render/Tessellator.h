#pragma once

#include "ideX/render/Path.h"

#include <memory>
#include <span>
#include <vector>

namespace mapbox::detail {
template <typename N>
class Earcut;
} // namespace mapbox::detail

namespace ideX {

struct TessVertex {
    Vec2 pos;     // user space
    float alpha;  // coverage (AA fringe, thin lines)
};

// One polyline / polygon outline fed to the tessellator.
struct TessContour {
    std::span<const Vec2> points;
    bool closed = false;
};

// ---------------------------------------------------------------------------
// Tessellator: converts strokes and fills into triangles with an anti-aliased
// fringe carried in vertex alpha. Output accumulates in `vertices` / `indices`
// until Clear(); scratch buffers (including earcut's node pool) are reused, so steady-state use does
// not allocate once the buffers have grown to the largest input.
//
// `aa` is the fringe width in user units (one device pixel), `tolerance` the max
// geometric error of round joins / caps in user units.
// ---------------------------------------------------------------------------
class Tessellator {
public:
    Tessellator();
    ~Tessellator();
    Tessellator(const Tessellator&) = delete;
    Tessellator& operator=(const Tessellator&) = delete;

    std::vector<TessVertex> vertices;
    std::vector<u32> indices;

    void Clear() {
        vertices.clear();
        indices.clear();
    }

    // Strokes polylines (joins, caps, dashes and trim from `style`). Joins between
    // segments do not overlap, so translucent strokes blend once.
    void Stroke(std::span<const TessContour> contours, const StrokeStyle& style, float aa, float tolerance);
    // Fills contours with `rule`. Contours that cross each other or themselves are first resolved into
    // simple outlines of the filled region; non-crossing contours are classified as outlines / holes by
    // nesting (even-odd: a contour inside an odd number of others is a hole) or by winding (non-zero).
    // A single convex contour takes a triangle-fan fast path, everything else goes through earcut.
    void Fill(std::span<const TessContour> contours, float aa, FillRule rule = FillRule::EvenOdd);

private:
    struct Piece {
        u32 begin, count;
        bool closed;
    };
    struct Ring {
        u32 begin, count;
        int depth;
        int parent;
        float area;
    };

    u32 V(Vec2 p, float a) {
        vertices.push_back({p, a});
        return u32(vertices.size() - 1);
    }
    void Tri(u32 a, u32 b, u32 c) {
        indices.push_back(a);
        indices.push_back(b);
        indices.push_back(c);
    }
    void Quad(u32 a, u32 b, u32 c, u32 d) {
        Tri(a, b, c);
        Tri(a, c, d);
    }

    void CleanContour(std::span<const Vec2> in, bool closed, std::vector<Vec2>& out, float eps) const;
    void BuildPieces(std::span<const TessContour> contours, const StrokeStyle& style, float eps);
    void AppendRange(u32 srcBegin, u32 srcCount, bool closed, float a, float b);
    void StrokePiece(const Vec2* p, u32 n, bool closed, const StrokeStyle& s, float aa, float tolerance);
    void Dot(Vec2 c, const StrokeStyle& s, float aa, float tolerance);
    void FillConvex(const Vec2* p, u32 n, float aa);
    void FillRingFringe(const Vec2* p, u32 n, float outSign, float aa, u32 coreBase);
    // Fill classification. Rings end up with depth 0 (outline), 1 (hole, `parent` = its outline) or
    // -1 (dropped); the even-odd nesting path keeps its original depth counting.
    bool FindCrossings();
    void ClassifyNonZero();
    void ResolveCrossings(FillRule rule);
    void AssignHoles();

    // Scratch.
    std::vector<Vec2> clean_;        // cleaned input contours
    std::vector<Piece> srcPieces_;   // ranges in clean_
    std::vector<Vec2> piecePts_;     // trimmed / dashed output
    std::vector<Piece> pieces_;      // ranges in piecePts_
    std::vector<Vec2> trimPts_;      // trimmed contours before dashing
    std::vector<Piece> trimPieces_;
    std::vector<u32> segIdx_;        // per segment: start(4) + end(4) vertex indices
    std::vector<Ring> rings_;
    std::vector<std::span<const Vec2>> polygon_;

    // Crossing resolution (only for contours that intersect themselves or each other).
    struct Crossing {
        u32 edge;   // edge = index of its start point in clean_
        float t;    // position along the edge
        u32 point;  // index in crossPts_
    };
    struct SubEdge {
        u32 from, to;  // vertex ids: clean_ index, or clean_.size() + crossPts_ index
        u32 edge;      // source edge
    };
    std::vector<u32> edgeNext_;   // per clean_ point: start of the following edge of its ring
    std::vector<u32> edgeOrder_;  // edges sorted by min y
    std::vector<Crossing> crossings_;
    std::vector<Vec2> crossPts_;
    std::vector<SubEdge> subEdges_;
    std::vector<u32> outStart_, outList_;
    std::vector<u8> used_;
    std::vector<Vec2> loopPts_;
    std::vector<u32> remap_;
    std::vector<u32> fillPos_;
    std::vector<Ring> loops_;
    std::unique_ptr<mapbox::detail::Earcut<u32>> earcut_;  // created on the first concave fill
};

} // namespace ideX
