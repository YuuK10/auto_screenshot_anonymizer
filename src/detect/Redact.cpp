// Port of python/auto_anonymizer/redact.py: box merging, pixelation and solid boxes.
#include "DetectApi.h"

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <vector>

namespace aa {

namespace {

// python redact._same_spot (boxes are normalized, coordinates are integers).
bool sameSpot(const Box& a, const Box& b) {
    const double ix = std::min(a.x1, b.x1) - std::max(a.x0, b.x0);
    const double iy = std::min(a.y1, b.y1) - std::max(a.y0, b.y0);
    if (ix <= 0 || iy <= 0) return false;
    const double inter = ix * iy;
    if (inter >= 0.8 * std::min(a.area(), b.area())) return true;
    // same text row: strong vertical overlap
    return iy >= 0.7 * std::min(a.y1 - a.y0, b.y1 - b.y0);
}

// dict.fromkeys(list): de-duplicate keeping the first occurrence order.
QStringList uniqueOrdered(const QStringList& items) {
    QStringList out;
    for (const QString& s : items)
        if (!out.contains(s)) out << s;
    return out;
}

}  // namespace

QVector<Box> mergeBoxes(const QVector<Box>& boxes) {
    QVector<Box> sorted;
    sorted.reserve(boxes.size());
    for (const Box& b : boxes) sorted.append(b.normalized());
    std::stable_sort(sorted.begin(), sorted.end(), [](const Box& p, const Box& q) {
        if (p.y0 != q.y0) return p.y0 < q.y0;
        return p.x0 < q.x0;
    });

    QVector<Box> result;
    for (Box b : sorted) {
        bool merged = true;
        while (merged) {
            merged = false;
            for (int i = 0; i < result.size(); ++i) {
                const Box r = result[i];
                if (!sameSpot(r, b)) continue;
                QStringList texts, cats, srcs;
                for (const QString& part : {r.text, b.text})
                    for (const QString& t : part.split(QStringLiteral(" | ")))
                        if (!t.isEmpty()) texts << t;
                for (const QString& part : {r.category, b.category}) cats << part.split(QLatin1Char('+'));
                for (const QString& part : {r.source, b.source}) srcs << part.split(QLatin1Char('+'));
                Box m;
                m.x0 = std::min(r.x0, b.x0);
                m.y0 = std::min(r.y0, b.y0);
                m.x1 = std::max(r.x1, b.x1);
                m.y1 = std::max(r.y1, b.y1);
                m.category = uniqueOrdered(cats).join(QLatin1Char('+'));
                m.text = uniqueOrdered(texts).join(QStringLiteral(" | "));
                m.source = uniqueOrdered(srcs).join(QLatin1Char('+'));
                m.reason = !r.reason.isEmpty() ? r.reason : b.reason;
                m.enabled = r.enabled || b.enabled;
                b = m;
                result.removeAt(i);
                merged = true;
                break;
            }
        }
        result.append(b);
    }
    return result;
}

QVector<Box> finalizeBoxes(const QVector<Box>& boxes, int padding, int width, int height) {
    QVector<Box> padded;
    padded.reserve(boxes.size());
    for (const Box& b : boxes) padded.append(b.padded(padding, width, height));
    return mergeBoxes(padded);
}

namespace {

// Pillow Resample.c, BOX filter on 8-bit channels: precompute_coeffs + normalize_coeffs_8bpc.
constexpr int kPrecisionBits = 32 - 8 - 2;

struct Coeffs {
    int ksize = 0;
    std::vector<int> bounds;  // xmin, xcount per output pixel
    std::vector<int> k;       // fixed-point weights, ksize per output pixel
};

Coeffs boxCoeffs(int inSize, int outSize) {
    Coeffs c;
    const double scale = double(inSize) / outSize;
    const double filterscale = std::max(1.0, scale);
    const double support = 0.5 * filterscale;
    c.ksize = int(std::ceil(support)) * 2 + 1;
    c.bounds.resize(size_t(outSize) * 2);
    c.k.assign(size_t(outSize) * c.ksize, 0);
    std::vector<double> kk(c.ksize);
    for (int xx = 0; xx < outSize; ++xx) {
        const double center = (xx + 0.5) * scale;
        const double ss = 1.0 / filterscale;
        int xmin = int(center - support + 0.5);
        if (xmin < 0) xmin = 0;
        int xmax = int(center + support + 0.5);
        if (xmax > inSize) xmax = inSize;
        xmax -= xmin;
        double ww = 0.0;
        for (int x = 0; x < xmax; ++x) {
            const double t = (x + xmin - center + 0.5) * ss;
            const double w = (t > -0.5 && t <= 0.5) ? 1.0 : 0.0;
            kk[x] = w;
            ww += w;
        }
        for (int x = 0; x < xmax; ++x) {
            if (ww != 0.0) kk[x] /= ww;
            const double v = kk[x] * (1 << kPrecisionBits);
            c.k[size_t(xx) * c.ksize + x] = v < 0 ? int(-0.5 + v) : int(0.5 + v);
        }
        c.bounds[size_t(xx) * 2] = xmin;
        c.bounds[size_t(xx) * 2 + 1] = xmax;
    }
    return c;
}

inline quint8 clip8(int v) {
    v >>= kPrecisionBits;
    return quint8(v < 0 ? 0 : (v > 255 ? 255 : v));
}

// 4 interleaved 8-bit channels, rows of `w` pixels.
using Pixels = std::vector<quint8>;

Pixels resampleHorizontal(const Pixels& in, int inW, int h, int outW) {
    const Coeffs c = boxCoeffs(inW, outW);
    Pixels out(size_t(outW) * h * 4);
    for (int y = 0; y < h; ++y) {
        for (int xx = 0; xx < outW; ++xx) {
            const int xmin = c.bounds[size_t(xx) * 2], xmax = c.bounds[size_t(xx) * 2 + 1];
            const int* k = &c.k[size_t(xx) * c.ksize];
            for (int ch = 0; ch < 4; ++ch) {
                int ss = 1 << (kPrecisionBits - 1);
                for (int x = 0; x < xmax; ++x) ss += in[(size_t(y) * inW + x + xmin) * 4 + ch] * k[x];
                out[(size_t(y) * outW + xx) * 4 + ch] = clip8(ss);
            }
        }
    }
    return out;
}

Pixels resampleVertical(const Pixels& in, int w, int inH, int outH) {
    const Coeffs c = boxCoeffs(inH, outH);
    Pixels out(size_t(w) * outH * 4);
    for (int yy = 0; yy < outH; ++yy) {
        const int ymin = c.bounds[size_t(yy) * 2], ymax = c.bounds[size_t(yy) * 2 + 1];
        const int* k = &c.k[size_t(yy) * c.ksize];
        for (int x = 0; x < w; ++x) {
            for (int ch = 0; ch < 4; ++ch) {
                int ss = 1 << (kPrecisionBits - 1);
                for (int y = 0; y < ymax; ++y) ss += in[(size_t(y + ymin) * w + x) * 4 + ch] * k[y];
                out[(size_t(yy) * w + x) * 4 + ch] = clip8(ss);
            }
        }
    }
    return out;
}

}  // namespace

void pixelateRect(QImage& image, const QRect& rect, int pixelSize) {
    // Like PIL crop(): the region keeps its full size and pixels outside the image are black
    // (QImage::copy fills them with 0); only the part inside the image is written back.
    const QRect r = rect.normalized();
    if (r.isEmpty() || !r.intersects(image.rect())) return;
    if (image.format() != QImage::Format_RGB32 && image.format() != QImage::Format_ARGB32 &&
        image.format() != QImage::Format_ARGB32_Premultiplied && image.depth() < 24)
        image = image.convertToFormat(QImage::Format_ARGB32);

    const int w = r.width(), h = r.height();
    const int sw = std::max(1, w / std::max(1, pixelSize));
    const int sh = std::max(1, h / std::max(1, pixelSize));

    const QImage region = image.copy(r).convertToFormat(QImage::Format_ARGB32);
    Pixels px(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y) memcpy(&px[size_t(y) * w * 4], region.constScanLine(y), size_t(w) * 4);

    // Pillow Image.resize((sw, sh), BOX): horizontal pass, then vertical pass.
    Pixels small = px;
    int curW = w;
    if (sw != w) {
        small = resampleHorizontal(small, w, h, sw);
        curW = sw;
    }
    if (sh != h) small = resampleVertical(small, curW, h, sh);

    // Pillow Image.resize((w, h), NEAREST): ImagingScaleAffine.
    const double ax = double(sw) / w, ay = double(sh) / h;
    std::vector<int> xin(static_cast<size_t>(w));
    double xo = ax * 0.5;
    for (int x = 0; x < w; ++x) {
        xin[size_t(x)] = std::min(sw - 1, std::max(0, int(xo)));
        xo += ax;
    }
    QImage out(w, h, QImage::Format_ARGB32);
    double yo = ay * 0.5;  // accumulated like Pillow, not (y + 0.5) * ay
    for (int y = 0; y < h; ++y) {
        const int yi = std::min(sh - 1, std::max(0, int(yo)));
        yo += ay;
        quint8* dst = out.scanLine(y);
        for (int x = 0; x < w; ++x) memcpy(dst + size_t(x) * 4, &small[(size_t(yi) * sw + xin[size_t(x)]) * 4], 4);
    }

    QPainter p(&image);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawImage(r.topLeft(), out);
}

QImage applyRedaction(const QImage& image, const QVector<Box>& boxes, RedactionStyle style, int pixelSize,
                      const QColor& boxColor) {
    QImage out = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    for (const Box& box : boxes) {
        if (!box.enabled) continue;
        const Box b = box.normalized();
        if (b.area() == 0) continue;
        if (style == RedactionStyle::SolidBox) {
            QPainter p(&out);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(b.rect(), boxColor);
        } else {
            pixelateRect(out, b.rect(), pixelSize);
        }
    }
    return out;
}

}  // namespace aa
