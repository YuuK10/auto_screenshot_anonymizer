// Golden test: python ocr.run_ocr on every sample (tests/golden/ocr_*.json).
// Acceptance: identical line text for at least 95 % of the lines, matched line boxes within 3 px.
#include "DetectInternal.h"
#include "Golden.h"
#include "OcrEngine.h"

#include <QDir>
#include <QElapsedTimer>
#include <QtTest>

#include <cmath>

using namespace aa;
using namespace aa::detail;

namespace {

// Qt cannot decode WebP: tests/detect/data holds a PNG made with PIL convert("RGB").
QImage loadSample(const QString& name) {
    QImage img(QStringLiteral(AA_SAMPLES_DIR "/") + name);
    if (img.isNull()) {
        const QString png = QFileInfo(name).completeBaseName() + QStringLiteral(".png");
        img.load(QStringLiteral(AA_TEST_DATA_DIR "/") + png);
    }
    return img;
}

double iou(const OcrLine& a, const OcrLine& b) {
    const double ix = std::min(a.x1, b.x1) - std::max(a.x0, b.x0);
    const double iy = std::min(a.y1, b.y1) - std::max(a.y0, b.y0);
    if (ix <= 0 || iy <= 0) return 0;
    const double inter = ix * iy;
    return inter / ((a.x1 - a.x0) * (a.y1 - a.y0) + (b.x1 - b.x0) * (b.y1 - b.y0) - inter);
}

}  // namespace

class TestOcr : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QElapsedTimer t;
        t.start();
        QString err;
        QVERIFY2(warmUpOcr(&err), qPrintable(err));
        qInfo("OCR warm-up: %lld ms", t.elapsed());
    }

    void cancelAndLimits() {
        const QImage img = loadSample(QStringLiteral("terminal.png"));
        QVERIFY(!img.isNull());
        CancelToken cancel;
        cancel.cancel();
        QVector<OcrLine> lines;
        QString err;
        bool cancelled = false;
        QVERIFY(!runOcr(img, &lines, &err, &cancel, &cancelled));
        QVERIFY(cancelled);
        QVERIFY(err.isEmpty());
        const Detection d = detect(img, DetectOptions{}, cancel);
        QVERIFY(d.cancelled);
        // > 40 megapixels: rejected before any copy (header-only check, no pixel data needed)
        const QImage huge(8000, 6000, QImage::Format_Grayscale8);
        QVERIFY(!runOcr(huge, &lines, &err));
        QVERIFY2(err.contains(QLatin1String("too large")), qPrintable(err));
    }

    void golden_data() {
        QTest::addColumn<QString>("file");
        const QStringList files = QDir(QStringLiteral(AA_GOLDEN_DIR)).entryList({QStringLiteral("ocr_*.json")}, QDir::Files, QDir::Name);
        QVERIFY(!files.isEmpty());
        for (const QString& f : files) QTest::newRow(qPrintable(f)) << f;
    }

    void golden() {
        QFETCH(QString, file);
        const QJsonObject g = golden::load(file);
        const QImage img = loadSample(g.value(QStringLiteral("image")).toString());
        QVERIFY(!img.isNull());
        QCOMPARE(img.width(), g.value(QStringLiteral("width")).toInt());
        QCOMPARE(img.height(), g.value(QStringLiteral("height")).toInt());
        const QVector<OcrLine> exp = golden::lines(g.value(QStringLiteral("lines")).toArray());

        QElapsedTimer t;
        t.start();
        QVector<OcrLine> got;
        QString err;
        QVERIFY2(runOcr(img, &got, &err), qPrintable(err));
        const qint64 ms = t.elapsed();

        // Match every expected line with the C++ line of best IoU.
        int sameText = 0, matched = 0, sameWordCount = 0;
        double maxBoxDiff = 0, maxWordDiff = 0;
        QStringList diffs;
        for (const OcrLine& e : exp) {
            int best = -1;
            double bestIou = 0;
            for (int i = 0; i < got.size(); ++i) {
                const double v = iou(e, got[i]);
                if (v > bestIou) {
                    bestIou = v;
                    best = i;
                }
            }
            if (best < 0 || bestIou < 0.5) {
                diffs << QStringLiteral("  missing: [%1] %2").arg(e.id).arg(e.text);
                continue;
            }
            const OcrLine& o = got[best];
            ++matched;
            if (o.text == e.text) ++sameText;
            else diffs << QStringLiteral("  text: '%1' vs '%2'").arg(o.text, e.text);
            maxBoxDiff = std::max({maxBoxDiff, std::fabs(o.x0 - e.x0), std::fabs(o.y0 - e.y0), std::fabs(o.x1 - e.x1),
                                   std::fabs(o.y1 - e.y1)});
            if (o.words.size() == e.words.size()) {
                ++sameWordCount;
                for (int w = 0; w < o.words.size(); ++w)
                    maxWordDiff = std::max({maxWordDiff, std::fabs(o.words[w].x0 - e.words[w].x0),
                                            std::fabs(o.words[w].y0 - e.words[w].y0), std::fabs(o.words[w].x1 - e.words[w].x1),
                                            std::fabs(o.words[w].y1 - e.words[w].y1)});
            }
        }
        const double rate = exp.isEmpty() ? 1.0 : double(sameText) / exp.size();
        qInfo("%s: %lld ms, lines C++ %d / Python %d, matched %d, same text %d (%.1f %%), max line box diff %.1f px, "
              "same word count %d, max word box diff %.1f px",
              qPrintable(file), ms, int(got.size()), int(exp.size()), matched, sameText, rate * 100, maxBoxDiff,
              sameWordCount, maxWordDiff);
        for (const QString& d : diffs) qInfo("%s", qPrintable(d));
        QVERIFY2(rate >= 0.95, "line text identical for less than 95 % of the lines");
        QVERIFY2(maxBoxDiff <= 3, "matched line boxes differ by more than 3 px");
    }
};

QTEST_GUILESS_MAIN(TestOcr)
#include "test_ocr.moc"
