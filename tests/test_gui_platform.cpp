// Checks that GUI tests (QTEST_MAIN, full QApplication) start and render on the headless
// platform selected by aa_add_test. Without an imported platform plugin they hang at startup.
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QTest>

class TestGuiPlatform : public QObject {
    Q_OBJECT
private slots:
    void platformIsHeadless() {
        QCOMPARE(QGuiApplication::platformName(), QStringLiteral("minimal"));
    }
    void widgetRendersToImage() {
        QLabel label;
        label.setStyleSheet(QStringLiteral("background: rgb(255, 0, 0);"));
        label.resize(20, 10);
        QImage image(label.size(), QImage::Format_ARGB32);
        image.fill(Qt::white);
        label.render(&image);
        QCOMPARE(image.pixelColor(5, 5), QColor(255, 0, 0));
    }
};

QTEST_MAIN(TestGuiPlatform)
#include "test_gui_platform.moc"
