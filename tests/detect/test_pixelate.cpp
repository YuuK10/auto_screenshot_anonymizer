// Golden test: python redact._pixelate (tests/golden/pixelate*.png), at most 1 level of
// difference per channel.
#include "DetectApi.h"
#include "Golden.h"

#include <QtTest>

#include <cstdlib>

using namespace aa;

class TestPixelate : public QObject {
    Q_OBJECT
private slots:
    void golden() {
        const QJsonObject g = golden::load(QStringLiteral("pixelate.json"));
        const QImage input(golden::path(g.value(QStringLiteral("input")).toString()));
        QVERIFY(!input.isNull());
        int overallMax = 0;
        for (const QJsonValue& cv : g.value(QStringLiteral("cases")).toArray()) {
            const QJsonObject c = cv.toObject();
            const QJsonArray b = c.value(QStringLiteral("box")).toArray();
            const QRect rect(b[0].toInt(), b[1].toInt(), b[2].toInt() - b[0].toInt(), b[3].toInt() - b[1].toInt());
            QImage img = input.convertToFormat(QImage::Format_RGB32);
            pixelateRect(img, rect, c.value(QStringLiteral("pixel_size")).toInt());
            const QImage exp = QImage(golden::path(c.value(QStringLiteral("output")).toString())).convertToFormat(QImage::Format_RGB32);
            QCOMPARE(img.size(), exp.size());
            int maxDiff = 0;
            for (int y = 0; y < img.height(); ++y) {
                const QRgb* p = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                const QRgb* q = reinterpret_cast<const QRgb*>(exp.constScanLine(y));
                for (int x = 0; x < img.width(); ++x) {
                    maxDiff = std::max({maxDiff, std::abs(qRed(p[x]) - qRed(q[x])), std::abs(qGreen(p[x]) - qGreen(q[x])),
                                        std::abs(qBlue(p[x]) - qBlue(q[x]))});
                }
            }
            qInfo("pixelate case %s: max channel difference %d", qPrintable(c.value(QStringLiteral("output")).toString()), maxDiff);
            overallMax = std::max(overallMax, maxDiff);
        }
        qInfo("pixelate: overall max channel difference %d", overallMax);
        QVERIFY(overallMax <= 1);
    }

    void solidBox() {
        QImage img(20, 10, QImage::Format_RGB32);
        img.fill(Qt::white);
        Box b{2, 2, 6, 5};
        const QImage out = applyRedaction(img, {b}, RedactionStyle::SolidBox, 12, Qt::black);
        QCOMPARE(out.pixel(2, 2), qRgb(0, 0, 0));
        QCOMPARE(out.pixel(5, 4), qRgb(0, 0, 0));
        QCOMPARE(out.pixel(6, 4), qRgb(255, 255, 255));
        QCOMPARE(out.pixel(5, 5), qRgb(255, 255, 255));
    }
};

QTEST_GUILESS_MAIN(TestPixelate)
#include "test_pixelate.moc"
