// Tight boxes (DetectOptions::tightBoxes): fits detected boxes to the text pixels ("ink") of
// the image, and pads them without covering neighbouring text (finalizeBoxes(image)).
//
// Security rule: a refined box must still cover every ink pixel of the matched characters.
// When unsure, an edge moves outward (it covers a whole extra glyph), never inward; when the
// background cannot be estimated, the unrefined box is kept.
#include "DetectInternal.h"

#include <QHash>

#include <algorithm>
#include <cmath>
#include <vector>

namespace aa::detail {

namespace {

// Rows of blank pixels tolerated inside the vertical ink run of one text line.
constexpr int kRowGap = 1;
// Minimum share of the pixels that the background color must cover.
constexpr double kMinBackgroundShare = 0.5;

inline int binOf(QRgb p) { return ((qRed(p) >> 4) << 8) | ((qGreen(p) >> 4) << 4) | (qBlue(p) >> 4); }

inline QRgb pixelAt(const QImage& img, int x, int y) {
    return reinterpret_cast<const QRgb*>(img.constScanLine(y))[x];
}

// Integer pixel rectangle covering the double rectangle, clipped to the image.
QRect pixelRect(const RectF& r, const QRect& bounds) {
    const int x0 = int(std::floor(std::min(r.x0, r.x1))), x1 = int(std::ceil(std::max(r.x0, r.x1)));
    const int y0 = int(std::floor(std::min(r.y0, r.y1))), y1 = int(std::ceil(std::max(r.y0, r.y1)));
    return QRect(QPoint(x0, y0), QPoint(x1 - 1, y1 - 1)) & bounds;
}

// Dominant color of a set of pixels: the most frequent 4-bit-per-channel bin; its share counts
// the neighbouring bins too, so a flat color on a bin boundary or slight noise still qualifies.
class BackgroundHistogram {
public:
    BackgroundHistogram() : hist_(4096, 0), sumR_(4096, 0), sumG_(4096, 0), sumB_(4096, 0) {}
    void add(QRgb p) {
        const int b = binOf(p);
        ++hist_[size_t(b)];
        sumR_[size_t(b)] += qRed(p);
        sumG_[size_t(b)] += qGreen(p);
        sumB_[size_t(b)] += qBlue(p);
        ++total_;
    }
    bool result(double minShare, QRgb* bg) const {
        if (total_ == 0) return false;
        const auto best = size_t(std::max_element(hist_.begin(), hist_.end()) - hist_.begin());
        const int br = int(best >> 8), bgc = int((best >> 4) & 15), bb = int(best & 15);
        long long near = 0;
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
    std::vector<long long> hist_, sumR_, sumG_, sumB_;
    long long total_ = 0;
};

// Ink analysis of one OCR line.
struct LineInk {
    bool ok = false;
    QRgb bg = 0;
    int top = 0, bottom = 0;  // ink rows of the whole line, inclusive
    int cx0 = 0;              // image x of colInk[0]
    std::vector<int> colInk;  // ink pixels per column over the rows top..bottom
    double avgChar = 8;       // average character advance (pixels)
    double shift = 0;         // x offset of the recognizer positions (see recognizerShift)

    bool ink(int x) const {
        const int i = x - cx0;
        return i >= 0 && i < int(colInk.size()) && colInk[size_t(i)] > 0;
    }
};

}  // namespace

int colorDistance(QRgb a, QRgb b) {
    return std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
}

bool estimateBackground(const QImage& rgb32, const QRect& rect, double minShare, QRgb* bg) {
    const QRect r = rect & rgb32.rect();
    if (r.isEmpty()) return false;
    BackgroundHistogram h;
    for (int y = r.top(); y <= r.bottom(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(rgb32.constScanLine(y));
        for (int x = r.left(); x <= r.right(); ++x) h.add(row[x]);
    }
    return h.result(minShare, bg);
}

struct InkRefiner::Impl {
    QImage img;
    const QVector<OcrLine>* lines = nullptr;
    mutable QHash<const OcrLine*, LineInk> cache;

    bool isInk(int x, int y, QRgb bg) const { return colorDistance(pixelAt(img, x, y), bg) > kInkThreshold; }

    // The CTC columns (character centers, and the word boxes built from them) are offset from
    // the glyphs by a few pixels, the same way along a line. Finds the x shift that puts the
    // most character boundaries (midpoints between neighbouring centers) on blank columns; the
    // middle of the best plateau centers the boundaries in the gaps. 0 when unsure.
    static double recognizerShift(const OcrLine& line, const LineInk& L) {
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
        if (bounds.size() < 3) return 0;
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
        if (best <= score(0)) return 0;
        // middle of the best shifts (they normally form one plateau: the width of the gaps)
        return 0.5 * (bestShifts.front() + bestShifts.back());
    }

    const LineInk& analyze(const OcrLine& line) const {
        auto it = cache.constFind(&line);
        if (it != cache.constEnd()) return *it;
        LineInk L;
        const QRect rect = pixelRect({line.x0, line.y0, line.x1, line.y1}, img.rect());
        const int n = std::max<int>(1, int(line.text.toUcs4().size()));
        if (!rect.isEmpty()) L.avgChar = std::max(2.0, double(rect.width()) / n);
        if (!rect.isEmpty() && estimateBackground(img, rect, kMinBackgroundShare, &L.bg)) {
            auto rowInk = [&](int y, int xa, int xb) {
                int c = 0;
                for (int x = xa; x <= xb; ++x) c += isInk(x, y, L.bg) ? 1 : 0;
                return c;
            };
            std::vector<int> rows(size_t(rect.height()));
            for (int y = rect.top(); y <= rect.bottom(); ++y) rows[size_t(y - rect.top())] = rowInk(y, rect.left(), rect.right());
            // start from the ink row nearest to the line center
            const int center = (rect.top() + rect.bottom()) / 2;
            int start = -1;
            for (int dist = 0; dist <= rect.height() && start < 0; ++dist) {
                for (int y : {center - dist, center + dist})
                    if (y >= rect.top() && y <= rect.bottom() && rows[size_t(y - rect.top())] > 0) {
                        start = y;
                        break;
                    }
            }
            if (start >= 0) {
                int top = start, bottom = start;
                for (int y = start - 1, gap = 0; y >= rect.top() && gap <= kRowGap; --y) {
                    if (rows[size_t(y - rect.top())] > 0) top = y, gap = 0;
                    else ++gap;
                }
                for (int y = start + 1, gap = 0; y <= rect.bottom() && gap <= kRowGap; ++y) {
                    if (rows[size_t(y - rect.top())] > 0) bottom = y, gap = 0;
                    else ++gap;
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
                    L.shift = recognizerShift(line, L);
                }
            }
        }
        return *cache.insert(&line, L);
    }
};

InkRefiner::InkRefiner(const QImage& image, const QVector<OcrLine>& lines) : d(new Impl) {
    d->img = image.convertToFormat(QImage::Format_RGB32);
    d->lines = &lines;
}

InkRefiner::~InkRefiner() { delete d; }

namespace {

// Snaps the horizontal extent ex0..ex1 to the glyph clusters of the line; `est` is returned
// unchanged when the span holds no ink.
RectF snapSpan(const LineInk& L, double ex0, double ex1, const RectF& est, int imageWidth) {
    const int lc = int(std::floor(ex0));
    const int rc = int(std::ceil(ex1)) - 1;
    if (rc < lc) return est;
    const int maxExt = std::max(2, int(std::lround(1.5 * L.avgChar)));
    const int halfChar = int(std::ceil(0.5 * L.avgChar));

    // Cluster [cs, ce] around column c, each side searched at most maxExt columns away;
    // false when the cluster is longer than that (underline, touching glyphs).
    auto cluster = [&](int c, int* cs, int* ce) {
        *cs = c;
        *ce = c;
        while (L.ink(*cs - 1) && c - *cs < maxExt) --*cs;
        while (L.ink(*ce + 1) && *ce - c < maxExt) ++*ce;
        return !L.ink(*cs - 1) && !L.ink(*ce + 1);
    };
    // An edge that enters a single glyph by a sliver only (at most a quarter of a glyph at
    // least 4 px wide) belongs to the gap next to it: that glyph is the neighbouring
    // character. Anywhere else inside a glyph, the edge moves outward to cover the glyph.
    auto sliver = [&](int width, int depth) { return width >= 4 && width <= 1.3 * L.avgChar && depth * 4 <= width; };

    int left, right, cs, ce;
    if (L.ink(lc)) {
        const bool bounded = cluster(lc, &cs, &ce);
        if (!bounded) left = lc - halfChar;  // endless cluster: half a character outward
        else if (sliver(ce - cs + 1, ce - lc + 1)) {
            left = ce + 1;
            while (left <= rc && !L.ink(left)) ++left;
            if (left > rc) return est;
        } else left = cs;  // inside a glyph cluster: extend outward to its start
    } else {
        // in a gap: move to the first ink of the span
        left = lc;
        while (left <= rc && !L.ink(left)) ++left;
        if (left > rc) return est;  // no ink at all in the span
    }
    if (L.ink(rc) && rc >= left) {
        const bool bounded = cluster(rc, &cs, &ce);
        if (!bounded) right = rc + halfChar;
        else if (sliver(ce - cs + 1, rc - cs + 1) && cs - 1 >= left) {
            right = cs - 1;
            while (right >= left && !L.ink(right)) --right;
            if (right < left) return est;
        } else right = ce;
    } else {
        right = rc;
        while (right >= left && !L.ink(right)) --right;
        if (right < left) return est;
    }
    left = std::max(0, left);
    right = std::min(imageWidth - 1, right);
    if (right < left) return est;
    return {double(left), double(L.top), double(right + 1), double(L.bottom + 1)};
}

}  // namespace

RectF InkRefiner::span(const OcrLine& line, const RectF& est) const {
    if (d->img.isNull()) return est;
    const LineInk& L = d->analyze(line);
    if (!L.ok) return est;
    return snapSpan(L, std::min(est.x0, est.x1) + L.shift, std::max(est.x0, est.x1) + L.shift, est, d->img.width());
}

RectF InkRefiner::wholeLine(const OcrLine& line) const {
    const RectF est{line.x0, line.y0, line.x1, line.y1};
    if (d->img.isNull()) return est;
    const LineInk& L = d->analyze(line);
    if (!L.ok) return est;
    // the detector line box is not offset like the recognizer positions: no shift
    return snapSpan(L, line.x0, line.x1, est, d->img.width());
}

RectF InkRefiner::region(const RectF& r) const {
    if (d->img.isNull()) return r;
    const RectF n{std::min(r.x0, r.x1), std::min(r.y0, r.y1), std::max(r.x0, r.x1), std::max(r.y0, r.y1)};

    // 1. OCR words inside the region: union of their refined boxes
    bool any = false;
    RectF u;
    for (const OcrLine& line : *d->lines) {
        for (const Word& w : line.words) {
            const double cx = (w.x0 + w.x1) / 2, cy = (w.y0 + w.y1) / 2;
            const double ix = std::min(w.x1, n.x1) - std::max(w.x0, n.x0);
            const double iy = std::min(w.y1, n.y1) - std::max(w.y0, n.y0);
            const double area = (w.x1 - w.x0) * (w.y1 - w.y0);
            const bool centerIn = cx >= n.x0 && cx <= n.x1 && cy >= n.y0 && cy <= n.y1;
            const bool mostlyIn = ix > 0 && iy > 0 && area > 0 && ix * iy >= 0.5 * area;
            if (!centerIn && !mostlyIn) continue;
            const RectF b = span(line, {w.x0, w.y0, w.x1, w.y1});
            if (!any) u = b, any = true;
            else u = {std::min(u.x0, b.x0), std::min(u.y0, b.y0), std::max(u.x1, b.x1), std::max(u.y1, b.y1)};
        }
    }
    if (any) return u;

    // 2. no OCR word: shrink to the non-background content (background from the region border)
    const QRect rect = pixelRect(n, d->img.rect());
    if (rect.width() < 3 || rect.height() < 3) return r;
    BackgroundHistogram h;
    const int ring = std::min({2, rect.width() / 2, rect.height() / 2});
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (x - rect.left() < ring || rect.right() - x < ring || y - rect.top() < ring || rect.bottom() - y < ring)
                h.add(pixelAt(d->img, x, y));
    QRgb bg;
    if (!h.result(kMinBackgroundShare, &bg)) return r;
    int x0 = rect.right() + 1, y0 = rect.bottom() + 1, x1 = rect.left() - 1, y1 = rect.top() - 1;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (d->isInk(x, y, bg)) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
            }
    if (x1 < x0) return r;  // nothing but background: keep the region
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
    return {double(x0), double(y0), double(x1 + 1), double(y1 + 1)};
}

}  // namespace aa::detail

namespace aa {

using namespace detail;

QVector<Box> finalizeBoxes(const QVector<Box>& boxes, int padding, const QImage& image) {
    if (image.isNull()) return mergeBoxes(boxes);
    const QImage img = image.convertToFormat(QImage::Format_RGB32);
    const int W = img.width(), H = img.height();
    QVector<Box> padded;
    padded.reserve(boxes.size());
    for (const Box& b : boxes) {
        Box n = b.normalized();
        int x0 = std::max(0, int(n.x0)), y0 = std::max(0, int(n.y0));
        int x1 = std::min(W, int(n.x1)), y1 = std::min(H, int(n.y1));  // exclusive
        // background = dominant color of the padding ring around the box
        QRgb bg = 0;
        bool known = false;
        if (padding > 0 && x1 > x0 && y1 > y0) {
            const QRect around =
                QRect(QPoint(x0 - padding, y0 - padding), QPoint(x1 + padding - 1, y1 + padding - 1)) & img.rect();
            BackgroundHistogram ring;
            for (int y = around.top(); y <= around.bottom(); ++y)
                for (int x = around.left(); x <= around.right(); ++x)
                    if (x < x0 || x >= x1 || y < y0 || y >= y1) ring.add(pixelAt(img, x, y));
            known = ring.result(kMinBackgroundShare, &bg);
        }
        if (!known) {
            padded.append(b.padded(padding, W, H));  // background unknown: plain padding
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
        n.x0 = x0;
        n.y0 = y0;
        n.x1 = x1;
        n.y1 = y1;
        padded.append(n);
    }
    return mergeBoxes(padded);
}

}  // namespace aa
