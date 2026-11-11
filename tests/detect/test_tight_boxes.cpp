// Tight boxes (DetectOptions::tightBoxes): CTC character centers, span estimates snapped to the
// text pixels, AI regions, and padding that stops before neighbouring text.
#include "DetectInternal.h"
#include "OcrEngine.h"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QtTest>

#include <climits>
#include <functional>

using namespace aa;
using namespace aa::detail;

namespace {

QImage loadSample(const QString& name) { return QImage(QStringLiteral(AA_SAMPLES_DIR "/") + name); }

// One drawn text line made of parts (e.g. label, value, suffix) drawn one after the other.
// The OcrLine mimics the recognizer output: words split on spaces, a line box larger than the
// glyphs (DBNet unclip), and exact character centers.
struct DrawnLine {
    OcrLine line;
    QStringList parts;
    QVector<double> partX;  // x of each part
    int baseline = 0;
};

struct Scene {
    QImage image;
    QColor bg, fg;
    QFont font;
    QVector<DrawnLine> lines;
    QVector<OcrLine> ocr;
    bool gradient = false;

    void paintBackground(QImage& img) const {
        if (!gradient) {
            img.fill(bg);
            return;
        }
        QPainter p(&img);
        QLinearGradient g(0, 0, img.width(), 0);
        g.setColorAt(0, Qt::white);
        g.setColorAt(1, Qt::black);
        p.fillRect(img.rect(), g);
    }

    // Draws only the parts selected by `which(line, part)` (all parts when empty).
    QImage render(const std::function<bool(int, int)>& which = {}) const {
        QImage img(image.size(), QImage::Format_RGB32);
        paintBackground(img);
        QPainter p(&img);
        p.setFont(font);
        p.setPen(fg);
        for (int li = 0; li < lines.size(); ++li)
            for (int pi = 0; pi < lines[li].parts.size(); ++pi)
                if (!which || which(li, pi)) p.drawText(QPointF(lines[li].partX[pi], lines[li].baseline), lines[li].parts[pi]);
        return img;
    }
};

Scene makeScene(const QColor& bg, const QColor& fg, const QVector<QStringList>& texts, int pitch, bool gradient = false,
                int pixelSize = 14, int boxMargin = 5) {
    Scene s;
    s.bg = bg;
    s.fg = fg;
    s.gradient = gradient;
    s.font = QFont(QStringLiteral("Arial"));
    s.font.setPixelSize(pixelSize);
    const QFontMetricsF fm(s.font);
    const double x = 10;
    int baseline = pixelSize * 17 / 10;
    for (int li = 0; li < texts.size(); ++li, baseline += pitch) {
        DrawnLine d;
        d.parts = texts[li];
        d.baseline = baseline;
        const QString text = d.parts.join(QString());
        double px = x;
        for (const QString& part : d.parts) {
            d.partX << px;
            px += fm.horizontalAdvance(part);
        }
        // character x positions, part by part (each part is drawn on its own)
        QVector<double> left, right;
        for (int pi = 0; pi < d.parts.size(); ++pi)
            for (int k = 0; k < d.parts[pi].size(); ++k) {
                left << d.partX[pi] + fm.horizontalAdvance(d.parts[pi].left(k));
                right << d.partX[pi] + fm.horizontalAdvance(d.parts[pi].left(k + 1));
            }
        OcrLine& l = d.line;
        l.id = li;
        l.text = text;
        l.x0 = x - 4;
        l.x1 = px + 4;
        l.y0 = baseline - fm.ascent() - boxMargin;  // unclipped DBNet box (5: reaches into the next lines)
        l.y1 = baseline + fm.descent() + boxMargin;
        int i = 0;
        while (i < text.size()) {
            if (text.at(i) == QLatin1Char(' ')) {
                ++i;
                continue;
            }
            int j = i;
            while (j < text.size() && text.at(j) != QLatin1Char(' ')) ++j;
            Word w;
            w.text = text.mid(i, j - i);
            w.x0 = left[i];
            w.x1 = right[j - 1];
            w.y0 = l.y0;
            w.y1 = l.y1;
            for (int k = i; k < j; ++k) w.charCenters << (left[k] + right[k]) / 2;
            l.words << w;
            i = j;
        }
        s.lines << d;
    }
    s.image = QImage(int(x + 30 * pixelSize), baseline + pitch, QImage::Format_RGB32);
    for (const DrawnLine& d : s.lines) s.ocr << d.line;
    s.image = s.render();
    return s;
}

// Pixels of `part` whose color differs from the background by more than `threshold`.
QVector<QPoint> inkOf(const Scene& s, const QImage& partImage, int threshold) {
    QImage blank(s.image.size(), QImage::Format_RGB32);
    s.paintBackground(blank);
    QVector<QPoint> out;
    for (int y = 0; y < partImage.height(); ++y)
        for (int x = 0; x < partImage.width(); ++x)
            if (colorDistance(partImage.pixel(x, y), blank.pixel(x, y)) > threshold) out << QPoint(x, y);
    return out;
}

bool inside(const RectF& r, const QPoint& p) { return p.x() >= r.x0 && p.x() < r.x1 && p.y() >= r.y0 && p.y() < r.y1; }
bool inside(const Box& b, const QPoint& p) { return p.x() >= b.x0 && p.x() < b.x1 && p.y() >= b.y0 && p.y() < b.y1; }

QString str(const RectF& r) { return QStringLiteral("(%1,%2)-(%3,%4)").arg(r.x0).arg(r.y0).arg(r.x1).arg(r.y1); }

// Ink pixels of part `pi` of line `li`.
QVector<QPoint> partInk(const Scene& s, int li, int pi, int threshold = kInkThreshold) {
    return inkOf(s, s.render([&](int l, int p) { return l == li && p == pi; }), threshold);
}

// Every point inside the box; on failure `why` names the first point outside.
bool coversAll(const RectF& r, const QVector<QPoint>& pts, QString* why) {
    for (const QPoint& p : pts)
        if (!inside(r, p)) {
            *why = QStringLiteral("pixel (%1,%2) outside %3").arg(p.x()).arg(p.y()).arg(str(r));
            return false;
        }
    return true;
}

// Horizontal ink extent [first, last] of `text` drawn alone at x on the scene baseline `li`.
QPair<int, int> glyphInk(const Scene& s, int li, const QString& text, double x) {
    QImage img(s.image.size(), QImage::Format_RGB32);
    img.fill(s.bg);
    {
        QPainter p(&img);
        p.setFont(s.font);
        p.setPen(s.fg);
        p.drawText(QPointF(x, s.lines[li].baseline), text);
    }
    int a = img.width(), b = -1;
    for (int y = 0; y < img.height(); ++y)
        for (int xx = 0; xx < img.width(); ++xx)
            if (colorDistance(img.pixel(xx, y), s.bg.rgb()) > kInkThreshold) a = std::min(a, xx), b = std::max(b, xx);
    return {a, b};
}

// Other text covered by box `r` of part `pi` of line `li`: ink of other lines, or of the
// other parts of the line beyond the one glyph next to the value or beyond the maximum outward
// move of an edge (two 5 px windows or 1.5 characters past the value ink; proportional glyphs
// often touch). Returns an empty string when nothing else is covered.
QString coveredOther(const Scene& s, int li, int pi, double x0, double y0, double x1, double y1, int threshold) {
    const RectF r{x0, y0, x1, y1};
    const QFontMetricsF fm(s.font);
    const DrawnLine& d = s.lines[li];
    const QPair<int, int> valueInk = glyphInk(s, li, d.parts[pi], d.partX[pi]);
    const double avg = (d.line.x1 - d.line.x0) / std::max<qsizetype>(1, d.line.text.size());
    const int maxMove = std::max(10, int(std::ceil(1.5 * avg))) + 5;  // + estimate error
    for (int l = 0; l < s.lines.size(); ++l)
        for (int p = 0; p < s.lines[l].parts.size(); ++p) {
            if (l == li && p == pi) continue;
            int lo = INT_MIN, hi = INT_MAX;  // columns where this part may be covered
            if (l != li || (p != pi - 1 && p != pi + 1)) lo = INT_MAX;  // nowhere
            else if (p == pi - 1) {
                const QString& t = d.parts[p];
                lo = glyphInk(s, li, t.right(1), d.partX[p] + fm.horizontalAdvance(t.left(t.size() - 1))).first;
                lo = std::min(lo, valueInk.first - maxMove);
            } else {
                hi = glyphInk(s, li, d.parts[p].left(1), d.partX[p]).second;
                hi = std::max(hi, valueInk.second + maxMove);
            }
            for (const QPoint& q : inkOf(s, s.render([&](int a, int b) { return a == l && b == p; }), threshold))
                if (inside(r, q) && !(q.x() >= lo && q.x() <= hi))
                    return QStringLiteral("line %1 part %2 pixel (%3,%4) inside %5").arg(l).arg(p).arg(q.x()).arg(q.y()).arg(str(r));
        }
    return QString();
}

// Refined box of part `pi` of line `li` (code point span inside the line text).
RectF refinedPart(const Scene& s, const InkRefiner& refiner, int li, int pi) {
    const DrawnLine& d = s.lines[li];
    int start = 0;
    for (int k = 0; k < pi; ++k) start += int(d.parts[k].size());
    const int end = start + int(d.parts[pi].size());
    return refiner.span(s.ocr[li], spanToBoxTight(s.ocr[li], start, end));
}

}  // namespace

class TestTightBoxes : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QString err;
        QVERIFY2(warmUpOcr(&err), qPrintable(err));
        // The synthetic scenes need real glyphs of the requested family (QT_QPA_PLATFORM must be
        // "minimal:enable_fonts": plain "minimal" draws empty boxes).
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(14);
        const QString family = QFontInfo(f).family();
        QVERIFY2(family == QStringLiteral("Arial"),
                 qPrintable(QStringLiteral("Font \"Arial\" not available (got \"%1\"); run with "
                                           "QT_QPA_PLATFORM=minimal:enable_fonts on Windows").arg(family)));
    }

    // CTC character centers: one per code point, increasing, inside the word box.
    void charCenters() {
        const QImage img = loadSample(QStringLiteral("http_request.png"));
        QVERIFY(!img.isNull());
        QVector<OcrLine> lines;
        QString err;
        QVERIFY2(runOcr(img, &lines, &err), qPrintable(err));
        int words = 0, filled = 0;
        for (const OcrLine& l : lines)
            for (const Word& w : l.words) {
                ++words;
                if (w.charCenters.isEmpty()) continue;
                ++filled;
                QCOMPARE(w.charCenters.size(), w.text.toUcs4().size());
                for (int k = 0; k < w.charCenters.size(); ++k) {
                    QVERIFY2(w.charCenters[k] >= w.x0 - 1 && w.charCenters[k] <= w.x1 + 1, qPrintable(w.text));
                    if (k > 0) QVERIFY2(w.charCenters[k] > w.charCenters[k - 1], qPrintable(w.text));
                }
            }
        QVERIFY(words > 0);
        QCOMPARE(filled, words);
    }

    // spanToBoxTight places partial-word edges between character centers; spanToBoxCp is unchanged.
    void spanEstimate() {
        OcrLine l;
        l.text = QStringLiteral("ab cdef");
        l.x0 = 0, l.x1 = 100, l.y0 = 0, l.y1 = 10;
        l.words << Word{QStringLiteral("ab"), 0, 0, 20, 10, {5, 15}};
        l.words << Word{QStringLiteral("cdef"), 30, 0, 100, 10, {32, 40, 60, 90}};
        const RectF t = spanToBoxTight(l, 4, 6);  // "de"
        QCOMPARE(t.x0, 36.0);
        QCOMPARE(t.x1, 75.0);
        const RectF r = spanToBoxCp(l, 4, 6);  // ratio: 30 + 70 * 1/4, 30 + 70 * 3/4
        QCOMPARE(r.x0, 47.5);
        QCOMPARE(r.x1, 82.5);
        l.words[1].charCenters.clear();
        const RectF f = spanToBoxTight(l, 4, 6);
        QCOMPARE(f.x0, 47.5);
        QCOMPARE(f.x1, 82.5);
    }

    void snapToInk_data() {
        QTest::addColumn<QColor>("bg");
        QTest::addColumn<QColor>("fg");
        QTest::newRow("dark-on-light") << QColor(255, 255, 255) << QColor(20, 20, 20);
        QTest::newRow("light-on-dark") << QColor(30, 32, 36) << QColor(225, 225, 225);
    }

    // Three tightly spaced lines, label + value on one line, proportional font.
    void snapToInk() {
        QFETCH(QColor, bg);
        QFETCH(QColor, fg);
        const Scene s = makeScene(bg, fg,
                                  {{QStringLiteral("Session: Jolly quip gyp")},
                                   {QStringLiteral("Token="), QStringLiteral("abcXYZ123secret"), QStringLiteral(" ok")},
                                   {QStringLiteral("Phone: "), QStringLiteral("555 0199"), QStringLiteral(" Jg")}},
                                  19, false, 14, 1);
        const InkRefiner refiner(s.image, s.ocr);
        struct Case {
            int line, part;
        };
        for (const Case c : {Case{1, 1}, Case{2, 1}}) {
            const RectF r = refinedPart(s, refiner, c.line, c.part);
            // covers every ink pixel of the value
            const QVector<QPoint> value =
                inkOf(s, s.render([&](int li, int pi) { return li == c.line && pi == c.part; }), kInkThreshold);
            QVERIFY(!value.isEmpty());
            for (const QPoint& p : value)
                QVERIFY2(inside(r, p), qPrintable(QStringLiteral("value pixel (%1,%2) outside %3").arg(p.x()).arg(p.y()).arg(str(r))));
            // covers no ink pixel of anything else (label, suffix, lines above and below)
            const QString other = coveredOther(s, c.line, c.part, r.x0, r.y0, r.x1, r.y1, kInkThreshold);
            QVERIFY2(other.isEmpty(), qPrintable(other));
        }
        // whole line fallback = ink extent of the line, inside the line box
        const RectF w = refiner.wholeLine(s.ocr[1]);
        for (const QPoint& p : inkOf(s, s.render([](int li, int) { return li == 1; }), kInkThreshold)) QVERIFY(inside(w, p));
        QVERIFY(w.y0 > s.ocr[1].y0 && w.y1 < s.ocr[1].y1);
    }

    // A gradient background cannot be estimated: the estimate is kept.
    void unreliableBackground() {
        const Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                                  {{QStringLiteral("Token="), QStringLiteral("abcXYZ123secret")}}, 19, true);
        const InkRefiner refiner(s.image, s.ocr);
        const RectF est = spanToBoxTight(s.ocr[0], 6, 21);
        const RectF r = refiner.span(s.ocr[0], est);
        QCOMPARE(r.x0, est.x0);
        QCOMPARE(r.y0, est.y0);
        QCOMPARE(r.x1, est.x1);
        QCOMPARE(r.y1, est.y1);
    }

    // AI regions: words inside the region give the refined union; otherwise the content.
    void regions() {
        Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                            {{QStringLiteral("Session: Jolly quip gyp")}, {QStringLiteral("Token="), QStringLiteral("abcXYZ123secret")}},
                            19);
        // a coarse region around line 1 that also cuts into line 0: the union of line 1 words
        const OcrLine& l1 = s.ocr[1];
        const InkRefiner refiner(s.image, s.ocr);
        const RectF region{l1.x0 - 6, l1.y0 - 6, l1.x1 + 6, l1.y1 + 2};
        const RectF r = refiner.region(region);
        for (const QPoint& p : inkOf(s, s.render([](int li, int) { return li == 1; }), kInkThreshold)) QVERIFY(inside(r, p));
        // ink of line 0 inside the region stays covered (it is not a word of the region)
        for (const QPoint& p : inkOf(s, s.render([](int li, int) { return li == 0; }), kInkThreshold))
            if (p.x() >= region.x0 && p.x() < region.x1 && p.y() >= region.y0 && p.y() < region.y1) QVERIFY(inside(r, p));
        // no OCR word: shrink to the drawn content
        QImage img(200, 120, QImage::Format_RGB32);
        img.fill(Qt::white);
        {
            QPainter p(&img);
            p.fillRect(QRect(60, 40, 30, 20), QColor(200, 30, 30));
        }
        const QVector<OcrLine> none;
        const InkRefiner r2(img, none);
        const RectF c = r2.region({40, 20, 120, 90});
        QCOMPARE(c.x0, 60.0);
        QCOMPARE(c.y0, 40.0);
        QCOMPARE(c.x1, 90.0);
        QCOMPARE(c.y1, 60.0);
        // a region cutting the shape finishes it (bounded)
        const RectF cut = r2.region({64, 20, 120, 90});
        QCOMPARE(cut.x0, 60.0);
    }

    // Narrow end glyphs (i, l, '.', ',', ') next to wide ones (m, w), inside and outside the
    // value: estimates off by up to 5 px either way, and character centers off by 4-5 px,
    // still cover every glyph of the value.
    void narrowEndGlyphs() {
        for (const QString& value : {QStringLiteral("imwl"), QStringLiteral(".wmi"), QStringLiteral("lmw,"),
                                     QStringLiteral("'mw."), QStringLiteral(",wm'")}) {
            const Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                                      {{QStringLiteral("Wm"), value, QStringLiteral("mW")}}, 19);
            const OcrLine& l = s.ocr[0];
            const QFontMetricsF fm(s.font);
            const double xa = s.lines[0].partX[1], xb = xa + fm.horizontalAdvance(value);
            const QVector<QPoint> ink = partInk(s, 0, 1);
            QVERIFY(!ink.isEmpty());
            QString why;
            {
                const InkRefiner refiner(s.image, s.ocr);
                for (int d0 = -5; d0 <= 5; ++d0)
                    for (int d1 = -5; d1 <= 5; ++d1) {
                        const RectF r = refiner.span(l, RectF{xa + d0, l.y0, xb + d1, l.y1});
                        QVERIFY2(coversAll(r, ink, &why),
                                 qPrintable(value + QStringLiteral(" offsets %1 %2: ").arg(d0).arg(d1) + why));
                    }
            }
            for (const double off : {-5.0, -4.0, 4.0, 5.0}) {
                QVector<OcrLine> shifted = s.ocr;
                for (Word& w : shifted[0].words)
                    for (double& c : w.charCenters) c += off;
                const InkRefiner refiner(s.image, shifted);
                const RectF r = refiner.span(shifted[0], estimateSpanTight(shifted[0], 2, 6));
                QVERIFY2(coversAll(r, ink, &why), qPrintable(value + QStringLiteral(" centers %1: ").arg(off) + why));
            }
        }
    }

    // wholeLine(): a detector box that cuts a sliver off the first or last glyph.
    void wholeLineCutBox() {
        const Scene s = makeScene(Qt::white, QColor(20, 20, 20), {{QStringLiteral("imw.mwl")}}, 19);
        const QVector<QPoint> ink = inkOf(s, s.render(), kInkThreshold);
        int a = INT_MAX, b = INT_MIN;
        for (const QPoint& p : ink) a = std::min(a, p.x()), b = std::max(b, p.x());
        QVector<OcrLine> lines = s.ocr;
        lines[0].x0 = a + 1;  // cuts the first column of 'i'
        lines[0].x1 = b;      // cuts the last column of 'l'
        const InkRefiner refiner(s.image, lines);
        QString why;
        QVERIFY2(coversAll(refiner.wholeLine(lines[0]), ink, &why), qPrintable(why));
    }
    // An edge that enters the first or last glyph by a sliver only must not drop that glyph
    // (wide and narrow glyphs).
    void glyphsAtSpanEdges() {
        for (const QString& value : {QStringLiteral("nmwu"), QStringLiteral("mwwm")}) {
            const Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                                      {{QStringLiteral("x="), value, QStringLiteral("=x")}}, 19);
            const InkRefiner refiner(s.image, s.ocr);
            const OcrLine& l = s.ocr[0];
            const QFontMetricsF fm(s.font);
            const double xa = s.lines[0].partX[1];
            const QPair<int, int> first = glyphInk(s, 0, value.left(1), xa);
            const QPair<int, int> last =
                glyphInk(s, 0, value.right(1), xa + fm.horizontalAdvance(value.left(value.size() - 1)));
            for (const int depth : {1, 2, 3}) {
                const RectF est{double(first.second + 1 - depth), l.y0, double(last.first + depth), l.y1};
                const RectF r = refiner.span(l, est);
                QString why;
                QVERIFY2(coversAll(r, partInk(s, 0, 1), &why), qPrintable(value + QStringLiteral(" depth %1: ").arg(depth) + why));
            }
        }
    }

    // Large font: i/j dots, accents and umlauts stay inside the line band, even with another
    // line close above.
    void accentsAndDots() {
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(36);
        const QFontMetricsF fm(f);
        const int pitch = int(std::ceil(fm.ascent() + fm.descent())) + 3;
        const Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                                  {{QStringLiteral("Jolly gyp quip")},
                                   {QStringLiteral("x "), QString::fromUtf8("\xc3\xaf\xc3\xad \xc3\xacij")},
                                   {QStringLiteral("x "), QString::fromUtf8("\xc3\x89\xc3\x88\xc3\x80\xc3\x96")}},
                                  pitch, false, 36);
        const InkRefiner refiner(s.image, s.ocr);
        QString why;
        const RectF whole = refiner.wholeLine(s.ocr[1]);
        QVERIFY2(coversAll(whole, inkOf(s, s.render([](int li, int) { return li == 1; }), kInkThreshold), &why), qPrintable(why));
        const RectF part = refinedPart(s, refiner, 1, 1);
        QVERIFY2(coversAll(part, partInk(s, 1, 1), &why), qPrintable(why));
        const RectF caps = refinedPart(s, refiner, 2, 1);
        QVERIFY2(coversAll(caps, partInk(s, 2, 1), &why), qPrintable(QStringLiteral("capitals: ") + why));
    }

    // A region with one word and a picture keeps the picture covered.
    void regionKeepsNonText() {
        const Scene s = makeScene(Qt::white, QColor(20, 20, 20), {{QStringLiteral("Name"), QStringLiteral(" Smith")}}, 19);
        QImage img = s.image.copy();
        const OcrLine& l = s.ocr[0];
        const QRect blob(int(l.x1) + 20, int(l.y0), 30, 26);
        {
            QPainter p(&img);
            p.fillRect(blob, QColor(90, 140, 200));
        }
        const InkRefiner refiner(img, s.ocr);
        const RectF r = refiner.region({l.x0 - 5, l.y0 - 4, double(blob.right()) + 8, double(blob.bottom()) + 6});
        QVERIFY(inside(r, blob.topLeft()) && inside(r, blob.bottomRight()));
        QString why;
        QVERIFY2(coversAll(r, inkOf(s, s.render(), kInkThreshold), &why), qPrintable(why));
    }

    // Fractional edges are floored (x0, y0) and ceiled (x1, y1), never truncated inward.
    void fractionalEdges() {
        QImage img(60, 60, QImage::Format_RGB32);
        img.fill(Qt::white);
        Box b;
        b.x0 = 10.6, b.y0 = 10.4, b.x1 = 20.4, b.y1 = 20.6;
        const Box p0 = finalizeBoxes({b}, 0, img).first();
        QCOMPARE(p0.rect(), QRect(QPoint(10, 10), QPoint(20, 20)));
        const Box p2 = finalizeBoxes({b}, 2, img).first();
        QCOMPARE(p2.rect(), QRect(QPoint(8, 8), QPoint(22, 22)));
    }

    // finalizeBoxes(image): padding covers the faint edges of the value and stops before the
    // other text; a glyph cut by the box keeps being covered; plain padding without background.
    void finalizePadding() {
        const Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                                  {{QStringLiteral("Session: Jolly quip gyp")},
                                   {QStringLiteral("Token="), QStringLiteral("abcXYZ123secret"), QStringLiteral(" ok")},
                                   {QStringLiteral("Phone: 555 0199 Jg")}},
                                  19, false, 14, 1);
        const InkRefiner refiner(s.image, s.ocr);
        const RectF r = refinedPart(s, refiner, 1, 1);
        Box b;
        b.x0 = r.x0, b.y0 = r.y0, b.x1 = r.x1, b.y1 = r.y1;
        const QVector<Box> fin = finalizeBoxes({b}, 4, s.image);
        QCOMPARE(fin.size(), 1);
        const Box& f = fin.first();
        QVERIFY(f.x0 <= b.x0 && f.y0 <= b.y0 && f.x1 >= b.x1 && f.y1 >= b.y1);
        QVERIFY(f.x1 - f.x0 > b.x1 - b.x0);  // some padding was added
        for (const QPoint& p : inkOf(s, s.render([](int li, int pi) { return li == 1 && pi == 1; }), 0))
            QVERIFY2(inside(f, p), qPrintable(QStringLiteral("value pixel (%1,%2)").arg(p.x()).arg(p.y())));
        const QString other = coveredOther(s, 1, 1, f.x0, f.y0, f.x1, f.y1, kStrongInkThreshold);
        QVERIFY2(other.isEmpty(), qPrintable(other));

        // a box cutting a glyph: the side keeps growing over it
        QImage img(120, 60, QImage::Format_RGB32);
        img.fill(Qt::white);
        {
            QPainter p(&img);
            p.fillRect(QRect(40, 20, 2, 10), Qt::black);
            p.fillRect(QRect(48, 20, 20, 2), Qt::black);  // crosses the right edge of the box
        }
        Box cut;
        cut.x0 = 40, cut.y0 = 20, cut.x1 = 60, cut.y1 = 30;
        const Box c = finalizeBoxes({cut}, 4, img).first();
        QCOMPARE(c.x1, 64.0);
        QCOMPARE(c.x0, 36.0);

        // gradient: no background, plain padding (same as the Python finalize)
        QImage grad(120, 60, QImage::Format_RGB32);
        for (int x = 0; x < grad.width(); ++x)
            for (int y = 0; y < grad.height(); ++y) grad.setPixel(x, y, qRgb(x * 2, x * 2, 255 - x * 2));
        const QVector<Box> plain = finalizeBoxes({cut}, 4, 120, 60);
        const QVector<Box> tight = finalizeBoxes({cut}, 4, grad);
        QCOMPARE(tight.size(), 1);
        QCOMPARE(tight.first().rect(), plain.first().rect());
    }

    // Real screenshots: every refined rule box stays inside the old box vertically, and
    // horizontally within about one character of it (an edge near or inside a glyph, or that cuts
    // a glyph, moves outward and may cover one neighbouring glyph); boxes of adjacent lines no
    // longer overlap vertically.
    void samples_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("http_request") << QStringLiteral("http_request.png");
        QTest::newRow("contact_card") << QStringLiteral("contact_card.png");
    }

    void samples() {
        QFETCH(QString, name);
        const QImage img = loadSample(name);
        QVERIFY(!img.isNull());
        QVector<OcrLine> lines;
        QString err;
        QVERIFY2(runOcr(img, &lines, &err), qPrintable(err));
        const Rules rules;
        const InkRefiner refiner(img, lines);
        struct Item {
            int line;
            RectF r;
        };
        QVector<Item> items;
        double oldH = 0, newH = 0;
        for (const OcrLine& l : lines) {
            for (const RuleMatch& m : rules.findMatches(l.text)) {
                const RectF old = spanToBox(l, m.start, m.end);
                const RectF est = spanToBoxTight(l, toCodePointIndex(l.text, m.start), toCodePointIndex(l.text, m.end));
                const RectF r = refiner.span(l, est);
                const double avg = (l.x1 - l.x0) / std::max<qsizetype>(1, l.text.size());
                QVERIFY2(r.x0 >= old.x0 - 1.2 * avg && r.y0 >= old.y0 && r.x1 <= old.x1 + 1.2 * avg && r.y1 <= old.y1,
                         qPrintable(QStringLiteral("%1: %2 not inside %3").arg(l.text.mid(m.start, m.end - m.start), str(r), str(old))));
                items << Item{l.id, r};
                oldH += old.y1 - old.y0;
                newH += r.y1 - r.y0;
            }
        }
        QVERIFY(!items.isEmpty());
        qInfo("%s: %lld rule boxes, mean height %.1f -> %.1f", qPrintable(name), qlonglong(items.size()),
              oldH / items.size(), newH / items.size());
        for (const Item& a : items)
            for (const Item& b : items) {
                if (a.line == b.line) continue;
                const bool xOverlap = std::min(a.r.x1, b.r.x1) > std::max(a.r.x0, b.r.x0);
                const bool yOverlap = std::min(a.r.y1, b.r.y1) > std::max(a.r.y0, b.r.y0);
                QVERIFY2(!(xOverlap && yOverlap), qPrintable(str(a.r) + QStringLiteral(" overlaps ") + str(b.r)));
            }
    }
};

QTEST_MAIN(TestTightBoxes)
#include "test_tight_boxes.moc"
