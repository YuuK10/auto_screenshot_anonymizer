// Tight boxes (DetectOptions::tightBoxes): fits detected boxes to the text pixels ("ink") of
// the image, and pads them without covering neighbouring text (finalizeBoxes(image)).
//
// Security rule: a refined box must still cover every ink pixel of the matched characters.
// When unsure, an edge moves outward (it covers a whole extra glyph), never inward; when the
// background cannot be estimated, the unrefined box is kept.
#include "DetectInternal.h"

#include <QHash>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <vector>

namespace aa::detail {

namespace {

// Minimum share of the pixels that the background color must cover.
constexpr double kMinBackgroundShare = 0.5;
// The recognizer shift is trusted when it puts at least this share of the character
// boundaries of the line on blank columns.
constexpr double kTrustedBoundaryShare = 0.6;

inline int binOf(QRgb p) { return ((qRed(p) >> 4) << 8) | ((qGreen(p) >> 4) << 4) | (qBlue(p) >> 4); }

inline QRgb pixelAt(const QImage& img, int x, int y) {
    return reinterpret_cast<const QRgb*>(img.constScanLine(y))[x];
}

// 32-bit pixels that pixelAt() can read directly (RGB32 / ARGB32), converting only when needed.
QImage asRgb32(const QImage& image) {
    if (image.format() == QImage::Format_RGB32 || image.format() == QImage::Format_ARGB32) return image;
    return image.convertToFormat(QImage::Format_RGB32);
}

// Integer pixel rectangle covering the double rectangle (floor of x0/y0, ceil of x1/y1),
// clipped to the image.
QRect pixelRect(const RectF& r, const QRect& bounds) {
    const int x0 = int(std::floor(std::min(r.x0, r.x1))), x1 = int(std::ceil(std::max(r.x0, r.x1)));
    const int y0 = int(std::floor(std::min(r.y0, r.y1))), y1 = int(std::ceil(std::max(r.y0, r.y1)));
    return QRect(QPoint(x0, y0), QPoint(x1 - 1, y1 - 1)) & bounds;
}

RectF unite(const RectF& a, const RectF& b) {
    return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)};
}

// Dominant color of a set of pixels: the most frequent 4-bit-per-channel bin; its share counts
// the neighbouring bins too, so a flat color on a bin boundary or slight noise still qualifies.
// Reusable: reset() clears only the bins that were used.
class BackgroundHistogram {
public:
    BackgroundHistogram() : hist_(4096, 0), sumR_(4096, 0), sumG_(4096, 0), sumB_(4096, 0) {}
    void reset() {
        for (const uint16_t b : used_) hist_[b] = 0, sumR_[b] = sumG_[b] = sumB_[b] = 0;
        used_.clear();
        total_ = 0;
    }
    void add(QRgb p) {
        const auto b = uint16_t(binOf(p));
        if (hist_[b]++ == 0) used_.push_back(b);
        sumR_[b] += qRed(p);
        sumG_[b] += qGreen(p);
        sumB_[b] += qBlue(p);
        ++total_;
    }
    bool result(double minShare, QRgb* bg) const {
        if (total_ == 0) return false;
        uint16_t best = used_.front();
        for (const uint16_t b : used_)
            if (hist_[b] > hist_[best]) best = b;
        const int br = best >> 8, bgc = (best >> 4) & 15, bb = best & 15;
        int64_t near = 0;
        for (int r = std::max(0, br - 1); r <= std::min(15, br + 1); ++r)
            for (int g = std::max(0, bgc - 1); g <= std::min(15, bgc + 1); ++g)
                for (int b = std::max(0, bb - 1); b <= std::min(15, bb + 1); ++b) near += hist_[size_t((r << 8) | (g << 4) | b)];
        if (double(near) < minShare * double(total_)) return false;
        const double n = double(hist_[best]);
        *bg = qRgb(int(std::lround(double(sumR_[best]) / n)), int(std::lround(double(sumG_[best]) / n)),
                   int(std::lround(double(sumB_[best]) / n)));
        return true;
    }

private:
    std::vector<int32_t> hist_;
    std::vector<int64_t> sumR_, sumG_, sumB_;  // per-bin color sums (can exceed 32 bits)
    std::vector<uint16_t> used_;
    int64_t total_ = 0;
};

// Ink analysis of one OCR line.
struct LineInk {
    bool ok = false;
    QRgb bg = 0;
    int top = 0, bottom = 0;     // ink rows of the line, inclusive
    int cx0 = 0;                 // image x of colInk[0]
    std::vector<int> colInk;     // ink pixels per column over the rows top..bottom
    double avgChar = 8;          // average character advance (pixels)
    double shift = 0;            // x offset of the recognizer positions (see recognizerShift)
    bool shiftTrusted = false;   // the character centers (plus shift) match the glyph gaps

    bool ink(int x) const {
        const int i = x - cx0;
        return i >= 0 && i < int(colInk.size()) && colInk[size_t(i)] > 0;
    }
};

// Edge information for snapSpan().
struct EdgeInfo {
    bool trusted = false;     // the edges may snap inward (complete centers, trusted shift)
    bool hasCenters = false;  // firstCenter / lastCenter are valid
    double firstCenter = 0, lastCenter = 0;
};

// Snaps the horizontal extent ex0..ex1 to the glyph clusters of the line. `est` is returned
// unchanged when the span holds no ink.
RectF snapSpan(const LineInk& L, double ex0, double ex1, const RectF& est, int imageWidth, const EdgeInfo& e) {
    const int lc = int(std::floor(ex0));
    const int rc = int(std::ceil(ex1)) - 1;
    if (rc < lc) return est;
    const int maxExt = std::max(2, int(std::lround(1.5 * L.avgChar)));
    const int halfChar = std::max(1, int(std::ceil(0.5 * L.avgChar)));

    // Cluster [cs, ce] around ink column c, each side searched at most maxExt columns away;
    // a side is unbounded when the cluster goes on further (underline, touching glyphs).
    int cs = 0, ce = 0;
    bool boundedL = true, boundedR = true;
    auto cluster = [&](int c) {
        cs = c;
        ce = c;
        while (L.ink(cs - 1) && c - cs < maxExt) --cs;
        while (L.ink(ce + 1) && ce - c < maxExt) ++ce;
        boundedL = !L.ink(cs - 1);
        boundedR = !L.ink(ce + 1);
    };
    // Outer edge of the cluster of ink column x (half a character beyond x when unbounded).
    auto startOf = [&](int x) {
        cluster(x);
        return boundedL ? cs : x - halfChar;
    };
    auto endOf = [&](int x) {
        cluster(x);
        return boundedR ? ce : x + halfChar;
    };
    // Trusted estimates only: an edge that enters a single glyph by a sliver (at most a
    // quarter of a glyph at least 4 px wide) belongs to the gap next to it.
    auto sliver = [&](int width, int depth) { return width >= 4 && width <= 1.3 * L.avgChar && depth * 4 <= width; };
    // Ink column nearest to x within half a character, outward side first on a tie.
    auto nearestInk = [&](int x, int outward) {
        if (L.ink(x)) return x;
        for (int dist = 1; dist <= halfChar; ++dist) {
            if (L.ink(x + outward * dist)) return x + outward * dist;
            if (L.ink(x - outward * dist)) return x - outward * dist;
        }
        return INT_MIN;
    };

    int left, right;
    if (e.trusted) {
        if (L.ink(lc)) {
            cluster(lc);
            if (!boundedL) left = lc - halfChar;
            else if (boundedR && sliver(ce - cs + 1, ce - lc + 1)) {
                left = ce + 1;  // across the gap that follows the sliver only
                while (left <= rc && !L.ink(left)) ++left;
            } else left = cs;
        } else {
            left = lc;  // in a gap: to the first ink, across this gap only
            while (left <= rc && !L.ink(left)) ++left;
        }
        // the glyph of the first character (its center) is always covered
        if (e.hasCenters) {
            const int x = nearestInk(int(std::floor(e.firstCenter)), -1);
            if (x != INT_MIN) left = std::min(left, startOf(x));
        }
    } else {
        // untrusted: never inward; include the glyphs within half a character outside the edge
        left = lc;
        for (int c = lc - halfChar; c <= lc; ++c)
            if (L.ink(c)) {
                left = startOf(c);
                break;
            }
    }

    if (e.trusted) {
        if (L.ink(rc)) {
            cluster(rc);
            if (!boundedR) right = rc + halfChar;
            else if (boundedL && sliver(ce - cs + 1, rc - cs + 1)) {
                right = cs - 1;
                while (right >= lc && !L.ink(right)) --right;
            } else right = ce;
        } else {
            right = rc;
            while (right >= lc && !L.ink(right)) --right;
        }
        if (e.hasCenters) {
            const int x = nearestInk(int(std::floor(e.lastCenter)), +1);
            if (x != INT_MIN) right = std::max(right, endOf(x));
        }
    } else {
        right = rc;
        for (int c = rc + halfChar; c >= rc; --c)
            if (L.ink(c)) {
                right = endOf(c);
                break;
            }
    }

    left = std::max(0, left);
    right = std::min(imageWidth - 1, right);
    if (right < left) return est;
    bool anyInk = false;
    for (int x = left; x <= right && !anyInk; ++x) anyInk = L.ink(x);
    if (!anyInk) return est;  // no ink at all in the span
    return {double(left), double(L.top), double(right + 1), double(L.bottom + 1)};
}

}  // namespace

int colorDistance(QRgb a, QRgb b) {
    return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
}

bool estimateBackground(const QImage& rgb32, const QRect& rect, double minShare, QRgb* bg) {
    const QRect r = rect & rgb32.rect();
    if (r.isEmpty()) return false;
    BackgroundHistogram h;
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x) h.add(pixelAt(rgb32, x, y));
    return h.result(minShare, bg);
}

// Single-thread: the line analyses are cached by the address of the line in `lines`.
struct InkRefiner::Impl {
    QImage img;
    const QVector<OcrLine>* lines = nullptr;
    mutable QHash<const OcrLine*, LineInk> cache;
    mutable BackgroundHistogram hist;

    bool isInk(int x, int y, QRgb bg) const { return colorDistance(pixelAt(img, x, y), bg) > kInkThreshold; }

    bool background(const QRect& rect, QRgb* bg) const {
        hist.reset();
        for (int y = rect.top(); y <= rect.bottom(); ++y)
            for (int x = rect.left(); x <= rect.right(); ++x) hist.add(pixelAt(img, x, y));
        return hist.result(kMinBackgroundShare, bg);
    }

    // The CTC columns (character centers, and the word boxes built from them) can be offset from
    // the glyphs by a few pixels, the same way along a line. Finds the x shift that puts the
    // most character boundaries (midpoints between neighbouring centers) on blank columns; the
    // middle of the best plateau centers the boundaries in the gaps. A shift other than 0 needs
    // at least 6 boundaries and a clear gain; the result is trusted when most boundaries fall
    // on blank columns.
    static void recognizerShift(const OcrLine& line, LineInk& L) {
        L.shift = 0;
        L.shiftTrusted = false;
        std::vector<double> bounds;
        const Word* prev = nullptr;
        for (const Word& w : line.words) {
            if (w.charCenters.isEmpty() || w.charCenters.size() != w.text.toUcs4().size()) {
                prev = nullptr;
                continue;
            }
            if (prev) bounds.push_back((prev->charCenters.last() + w.charCenters.first()) / 2);
            for (int k = 1; k < w.charCenters.size(); ++k) bounds.push_back((w.charCenters[k - 1] + w.charCenters[k]) / 2);
            prev = &w;
        }
        if (bounds.size() < 6) return;
        const int range = std::min(6, int(0.4 * L.avgChar));
        auto score = [&](int s) {
            int n = 0;
            for (double b : bounds) n += L.ink(int(std::floor(b + s))) ? 0 : 1;
            return n;
        };
        int best = -1;
        std::vector<int> bestShifts;
        for (int s = -range; s <= range; ++s) {
            const int sc = score(s);
            if (sc > best) {
                best = sc;
                bestShifts.clear();
            }
            if (sc == best) bestShifts.push_back(s);
        }
        const int s0 = score(0);
        int kept = s0;
        if (best > s0 + 1) {
            // middle of the best shifts (they normally form one plateau: the width of the gaps)
            L.shift = 0.5 * (bestShifts.front() + bestShifts.back());
            kept = best;
        }
        L.shiftTrusted = kept >= kTrustedBoundaryShare * double(bounds.size());
    }

    // Vertical extent: the ink rows of the line rect, split only to leave out ink that belongs
    // to another line (a run of rows nearer to the center of another line overlapping it
    // horizontally), or after a blank gap larger than a quarter of the line height.
    const LineInk& analyze(const OcrLine& line) const {
        auto it = cache.constFind(&line);
        if (it != cache.constEnd()) return *it;
        LineInk L;
        const QRect rect = pixelRect({line.x0, line.y0, line.x1, line.y1}, img.rect());
        const int n = std::max<int>(1, int(line.text.toUcs4().size()));
        if (!rect.isEmpty()) L.avgChar = std::max(2.0, double(rect.width()) / n);
        if (!rect.isEmpty() && background(rect, &L.bg)) {
            auto rowInk = [&](int y, int xa, int xb) {
                int c = 0;
                for (int x = xa; x <= xb; ++x) c += isInk(x, y, L.bg) ? 1 : 0;
                return c;
            };
            std::vector<int> rows(size_t(rect.height()));
            for (int y = rect.top(); y <= rect.bottom(); ++y) rows[size_t(y - rect.top())] = rowInk(y, rect.left(), rect.right());
            struct Run {
                int a, b;
            };
            std::vector<Run> runs;
            for (int y = rect.top(); y <= rect.bottom(); ++y) {
                if (rows[size_t(y - rect.top())] == 0) continue;
                if (!runs.empty() && runs.back().b == y - 1) runs.back().b = y;
                else runs.push_back({y, y});
            }
            const double selfC = (line.y0 + line.y1) / 2;
            std::vector<double> others;
            for (const OcrLine& o : *lines)
                if (&o != &line && o.x1 > line.x0 && o.x0 < line.x1) others.push_back((o.y0 + o.y1) / 2);
            auto owned = [&](const Run& r) {
                const double yc = (r.a + r.b) / 2.0, dSelf = std::abs(yc - selfC);
                for (double oc : others)
                    if (std::abs(yc - oc) < dSelf) return false;
                return true;
            };
            // start from the run nearest to the line center
            int start = -1;
            double bestDist = 1e18;
            for (int i = 0; i < int(runs.size()); ++i) {
                const double dist = selfC < runs[size_t(i)].a ? runs[size_t(i)].a - selfC
                                    : selfC > runs[size_t(i)].b ? selfC - runs[size_t(i)].b
                                                                : 0;
                if (dist < bestDist) bestDist = dist, start = i;
            }
            if (start >= 0) {
                const int maxGap = std::max(2, rect.height() / 4);
                int top = runs[size_t(start)].a, bottom = runs[size_t(start)].b;
                for (int i = start - 1; i >= 0; --i) {
                    if (!owned(runs[size_t(i)]) || top - runs[size_t(i)].b - 1 > maxGap) break;
                    top = runs[size_t(i)].a;
                }
                for (int i = start + 1; i < int(runs.size()); ++i) {
                    if (!owned(runs[size_t(i)]) || runs[size_t(i)].a - bottom - 1 > maxGap) break;
                    bottom = runs[size_t(i)].b;
                }
                // ink run cut by the line box: follow it outward (never cut a glyph)
                const int ext = std::max(2, rect.height() / 4);
                if (top == rect.top())
                    while (top > 0 && rect.top() - top < ext && rowInk(top - 1, rect.left(), rect.right()) > 0) --top;
                if (bottom == rect.bottom())
                    while (bottom < img.height() - 1 && bottom - rect.bottom() < ext &&
                           rowInk(bottom + 1, rect.left(), rect.right()) > 0)
                        ++bottom;
                // a band much thinner than the line box is suspicious: keep the estimate
                if (bottom - top + 1 >= std::max(2, rect.height() / 5)) {
                    L.top = top;
                    L.bottom = bottom;
                    const int margin = rect.height() + int(std::ceil(2 * L.avgChar));
                    L.cx0 = std::max(0, rect.left() - margin);
                    const int cx1 = std::min(img.width() - 1, rect.right() + margin);
                    L.colInk.assign(size_t(cx1 - L.cx0 + 1), 0);
                    for (int y = top; y <= bottom; ++y)
                        for (int x = L.cx0; x <= cx1; ++x)
                            if (isInk(x, y, L.bg)) ++L.colInk[size_t(x - L.cx0)];
                    L.ok = true;
                    recognizerShift(line, L);
                }
            }
        }
        return *cache.insert(&line, L);
    }
};

InkRefiner::InkRefiner(const QImage& image, const QVector<OcrLine>& lines) : d(new Impl) {
    d->img = asRgb32(image);
    d->lines = &lines;
}

InkRefiner::~InkRefiner() { delete d; }

RectF InkRefiner::span(const OcrLine& line, const SpanEstimate& est) const {
    if (d->img.isNull()) return est.box;
    const LineInk& L = d->analyze(line);
    if (!L.ok) return est.box;
    // the shift only ever widens the estimate
    const double x0 = std::min(est.box.x0, est.box.x1), x1 = std::max(est.box.x0, est.box.x1);
    EdgeInfo e;
    e.trusted = est.trusted && L.shiftTrusted;
    e.hasCenters = est.trusted;
    e.firstCenter = est.firstCenter + L.shift;
    e.lastCenter = est.lastCenter + L.shift;
    return snapSpan(L, std::min(x0, x0 + L.shift), std::max(x1, x1 + L.shift), est.box, d->img.width(), e);
}

RectF InkRefiner::span(const OcrLine& line, const RectF& est) const {
    SpanEstimate e;
    e.box = est;
    return span(line, e);
}

RectF InkRefiner::wholeLine(const OcrLine& line) const {
    const RectF est{line.x0, line.y0, line.x1, line.y1};
    if (d->img.isNull()) return est;
    const LineInk& L = d->analyze(line);
    if (!L.ok) return est;
    // The detector line box encloses the whole line and is not offset like the recognizer
    // positions: its edges may snap inward across the blank margin.
    EdgeInfo e;
    e.trusted = true;
    return snapSpan(L, line.x0, line.x1, est, d->img.width(), e);
}

RectF InkRefiner::region(const RectF& r) const {
    if (d->img.isNull()) return r;
    const RectF n{std::min(r.x0, r.x1), std::min(r.y0, r.y1), std::max(r.x0, r.x1), std::max(r.y0, r.y1)};

    // 1. OCR words inside the region (center inside, or at least half of the word): their
    // refined boxes tighten the text.
    QVector<RectF> words;
    for (const OcrLine& line : *d->lines) {
        for (const Word& w : line.words) {
            const double cx = (w.x0 + w.x1) / 2, cy = (w.y0 + w.y1) / 2;
            const double ix = std::min(w.x1, n.x1) - std::max(w.x0, n.x0);
            const double iy = std::min(w.y1, n.y1) - std::max(w.y0, n.y0);
            const double area = (w.x1 - w.x0) * (w.y1 - w.y0);
            const bool centerIn = cx >= n.x0 && cx <= n.x1 && cy >= n.y0 && cy <= n.y1;
            const bool mostlyIn = ix > 0 && iy > 0 && area > 0 && ix * iy >= 0.5 * area;
            if (!centerIn && !mostlyIn) continue;
            SpanEstimate e;
            e.box = {w.x0, w.y0, w.x1, w.y1};
            if (!w.charCenters.isEmpty() && w.charCenters.size() == w.text.toUcs4().size()) {
                e.trusted = true;
                e.firstCenter = w.charCenters.first();
                e.lastCenter = w.charCenters.last();
            }
            words << span(line, e);
        }
    }

    // 2. everything else in the region (pictures, signatures, words mostly outside it): the
    // ink bounding box, with the background taken on the region border.
    const QRect rect = pixelRect(n, d->img.rect());
    auto withWords = [&](RectF acc) {
        for (const RectF& w : words) acc = unite(acc, w);
        return acc;
    };
    if (rect.width() < 3 || rect.height() < 3) return withWords(r);
    d->hist.reset();
    const int ring = std::min({2, rect.width() / 2, rect.height() / 2});
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        const bool edgeRow = y - rect.top() < ring || rect.bottom() - y < ring;
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (edgeRow || x - rect.left() < ring || rect.right() - x < ring) d->hist.add(pixelAt(d->img, x, y));
    }
    QRgb bg;
    if (!d->hist.result(kMinBackgroundShare, &bg)) return withWords(r);  // unknown background: keep it all
    auto inWord = [&](int x, int y) {
        for (const RectF& w : words)
            if (x >= w.x0 && x < w.x1 && y >= w.y0 && y < w.y1) return true;
        return false;
    };
    int x0 = rect.right() + 1, y0 = rect.bottom() + 1, x1 = rect.left() - 1, y1 = rect.top() - 1;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (d->isInk(x, y, bg) && !inWord(x, y)) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
    if (x1 < x0) return words.isEmpty() ? r : withWords(words.first());  // nothing else in the region
    // content cut by the region edge: finish the glyph (bounded growth)
    auto colHasInk = [&](int x) {
        for (int y = y0; y <= y1; ++y)
            if (d->isInk(x, y, bg)) return true;
        return false;
    };
    auto rowHasInk = [&](int y) {
        for (int x = x0; x <= x1; ++x)
            if (d->isInk(x, y, bg)) return true;
        return false;
    };
    const int extX = std::max(4, rect.width() / 10), extY = std::max(4, rect.height() / 10);
    if (x0 == rect.left())
        while (x0 > 0 && rect.left() - x0 < extX && colHasInk(x0 - 1)) --x0;
    if (x1 == rect.right())
        while (x1 < d->img.width() - 1 && x1 - rect.right() < extX && colHasInk(x1 + 1)) ++x1;
    if (y0 == rect.top())
        while (y0 > 0 && rect.top() - y0 < extY && rowHasInk(y0 - 1)) --y0;
    if (y1 == rect.bottom())
        while (y1 < d->img.height() - 1 && y1 - rect.bottom() < extY && rowHasInk(y1 + 1)) ++y1;
    return withWords({double(x0), double(y0), double(x1 + 1), double(y1 + 1)});
}

}  // namespace aa::detail

namespace aa {

using namespace detail;

QVector<Box> finalizeBoxes(const QVector<Box>& boxes, int padding, const QImage& image) {
    if (image.isNull()) return mergeBoxes(boxes);
    const QImage img = asRgb32(image);
    const int W = img.width(), H = img.height();
    BackgroundHistogram ring;
    QVector<Box> padded;
    padded.reserve(boxes.size());
    for (const Box& b : boxes) {
        // floor x0/y0, ceil x1/y1 (never cut a fractional edge inward), then clamp
        int x0 = std::clamp(int(std::floor(std::min(b.x0, b.x1))), 0, W);
        int y0 = std::clamp(int(std::floor(std::min(b.y0, b.y1))), 0, H);
        int x1 = std::clamp(int(std::ceil(std::max(b.x0, b.x1))), 0, W);  // exclusive
        int y1 = std::clamp(int(std::ceil(std::max(b.y0, b.y1))), 0, H);
        Box n = b;
        auto store = [&]() {
            n.x0 = x0;
            n.y0 = y0;
            n.x1 = x1;
            n.y1 = y1;
            padded.append(n);
        };
        // background = dominant color of the padding ring around the box (its four strips)
        QRgb bg = 0;
        bool known = false;
        if (padding > 0 && x1 > x0 && y1 > y0) {
            const QRect around =
                QRect(QPoint(x0 - padding, y0 - padding), QPoint(x1 + padding - 1, y1 + padding - 1)) & img.rect();
            ring.reset();
            for (int y = around.top(); y <= around.bottom(); ++y) {
                const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                if (y < y0 || y >= y1) {
                    for (int x = around.left(); x <= around.right(); ++x) ring.add(row[x]);
                } else {
                    for (int x = around.left(); x < x0; ++x) ring.add(row[x]);
                    for (int x = x1; x <= around.right(); ++x) ring.add(row[x]);
                }
            }
            known = ring.result(kMinBackgroundShare, &bg);
        }
        if (!known) {
            // background unknown: plain padding
            x0 = std::max(0, x0 - padding);
            y0 = std::max(0, y0 - padding);
            x1 = std::min(W, x1 + padding);
            y1 = std::min(H, y1 + padding);
            store();
            continue;
        }
        auto ink = [&](int x, int y, int threshold) { return colorDistance(pixelAt(img, x, y), bg) > threshold; };
        // A strip pixel with strong ink blocks the side, unless the pixel just inside the box is
        // ink too: then it is the box's own glyph continuing outward and must stay covered.
        auto blockedCol = [&](int x, int inside) {
            for (int y = y0; y < y1; ++y)
                if (ink(x, y, kStrongInkThreshold) && !ink(inside, y, kInkThreshold)) return true;
            return false;
        };
        auto blockedRow = [&](int y, int inside) {
            for (int x = x0; x < x1; ++x)
                if (ink(x, y, kStrongInkThreshold) && !ink(x, inside, kInkThreshold)) return true;
            return false;
        };
        bool growL = true, growR = true, growT = true, growB = true;
        for (int step = 0; step < padding; ++step) {
            if (growL) {
                if (x0 <= 0 || blockedCol(x0 - 1, x0)) growL = false;
                else --x0;
            }
            if (growR) {
                if (x1 >= W || blockedCol(x1, x1 - 1)) growR = false;
                else ++x1;
            }
            if (growT) {
                if (y0 <= 0 || blockedRow(y0 - 1, y0)) growT = false;
                else --y0;
            }
            if (growB) {
                if (y1 >= H || blockedRow(y1, y1 - 1)) growB = false;
                else ++y1;
            }
        }
        store();
    }
    return mergeBoxes(padded);
}

}  // namespace aa
