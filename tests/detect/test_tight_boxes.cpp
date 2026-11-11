// Tight boxes (DetectOptions::tightBoxes): CTC character centers, span estimates snapped to the
// text pixels, AI regions, and padding that stops before neighbouring text.
#include "DetectInternal.h"
#include "OcrEngine.h"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QtTest>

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

Scene makeScene(const QColor& bg, const QColor& fg, const QVector<QStringList>& texts, int pitch, bool gradient = false) {
    Scene s;
    s.bg = bg;
    s.fg = fg;
    s.gradient = gradient;
    s.font = QFont(QStringLiteral("Arial"));
    s.font.setPixelSize(14);
    const QFontMetricsF fm(s.font);
    const double x = 10;
    int baseline = 24;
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
        l.y0 = baseline - fm.ascent() - 5;  // unclipped DBNet box: reaches into the next lines
        l.y1 = baseline + fm.descent() + 5;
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
    s.image = QImage(int(x + 420), baseline + pitch, QImage::Format_RGB32);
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
                                  19);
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
            const QVector<QPoint> other =
                inkOf(s, s.render([&](int li, int pi) { return !(li == c.line && pi == c.part); }), kInkThreshold);
            for (const QPoint& p : other)
                QVERIFY2(!inside(r, p), qPrintable(QStringLiteral("other pixel (%1,%2) inside %3").arg(p.x()).arg(p.y()).arg(str(r))));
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
        for (const QPoint& p : inkOf(s, s.render([](int li, int) { return li == 0; }), kInkThreshold)) QVERIFY(!inside(r, p));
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

    // finalizeBoxes(image): padding covers the faint edges of the value and stops before the
    // other text; a glyph cut by the box keeps being covered; plain padding without background.
    void finalizePadding() {
        const Scene s = makeScene(Qt::white, QColor(20, 20, 20),
                                  {{QStringLiteral("Session: Jolly quip gyp")},
                                   {QStringLiteral("Token="), QStringLiteral("abcXYZ123secret"), QStringLiteral(" ok")},
                                   {QStringLiteral("Phone: 555 0199 Jg")}},
                                  19);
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
        for (const QPoint& p : inkOf(s, s.render([](int li, int pi) { return !(li == 1 && pi == 1); }), kStrongInkThreshold))
            QVERIFY2(!inside(f, p), qPrintable(QStringLiteral("other pixel (%1,%2)").arg(p.x()).arg(p.y())));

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

    // Real screenshots: every refined rule box stays inside the old box (horizontally inside the
    // old padded box: an edge that cuts a glyph moves outward to cover it), and boxes of adjacent
    // lines no longer overlap vertically.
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
                QVERIFY2(r.x0 >= old.x0 - 4 && r.y0 >= old.y0 && r.x1 <= old.x1 + 4 && r.y1 <= old.y1,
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
