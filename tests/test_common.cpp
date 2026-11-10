// Tests for the shared contracts in src/common (orchestrator).
#include "AppSettings.h"
#include "DetectApi.h"
#include "Models.h"

#include <QtTest>

class TestCommon : public QObject {
    Q_OBJECT
private slots:
    void boxNormalizedRoundsLikePython() {
        // Python round(): ties to even.
        aa::Box b{2.5, 3.5, 0.4, 1.6};
        const aa::Box n = b.normalized();
        QCOMPARE(n.x0, 0.0);
        QCOMPARE(n.x1, 2.0);
        QCOMPARE(n.y0, 2.0);
        QCOMPARE(n.y1, 4.0);
    }
    void boxPaddedClamps() {
        aa::Box b{1, 1, 99, 49};
        const aa::Box p = b.padded(4, 100, 50);
        QCOMPARE(p.x0, 0.0);
        QCOMPARE(p.y0, 0.0);
        QCOMPARE(p.x1, 100.0);
        QCOMPARE(p.y1, 50.0);
        QCOMPARE(p.rect(), QRect(0, 0, 100, 50));
    }
    void boxOverlaps() {
        aa::Box a{0, 0, 10, 10}, b{10, 0, 20, 10}, c{5, 5, 15, 15};
        QVERIFY(!a.overlaps(b));
        QVERIFY(a.overlaps(c));
        QVERIFY(a.containsPoint(10, 10));
    }
    void settingsDefaults() {
        const aa::AppSettings s = aa::AppSettings::defaults();
        QCOMPARE(s.enabledCategories, aa::sensitiveCategories());
        QCOMPARE(aa::sensitiveCategories().size(), 16);
        QCOMPARE(s.ollamaModel, QStringLiteral("gemma4:e4b"));
        QVERIFY(!s.saveFolder.isEmpty());
    }
    void settingsFileInRoamingAppData() {
        const QString expected = QDir(qEnvironmentVariable("APPDATA")).filePath(
            QStringLiteral("AutoAnonymizer/settings.ini"));
        QCOMPARE(aa::AppSettings::filePath(), expected);
    }
    void settingsSaveDropsRemovedCustomRules() {
        // A shorter rule list must not leave stale rows in the INI file.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray oldAppData = qgetenv("APPDATA");
        qputenv("APPDATA", QDir::toNativeSeparators(dir.path()).toLocal8Bit());
        aa::AppSettings s = aa::AppSettings::defaults();
        s.customRules = {{QStringLiteral("a\\d+"), QStringLiteral("other"), 0},
                         {QStringLiteral("b\\d+"), QStringLiteral("other"), 0}};
        s.save();
        s.customRules.clear();
        s.save();
        QFile f(aa::AppSettings::filePath());
        const bool opened = f.open(QIODevice::ReadOnly);
        const QByteArray ini = opened ? f.readAll() : QByteArray();
        const aa::AppSettings loaded = aa::AppSettings::load();
        qputenv("APPDATA", oldAppData);
        QVERIFY(opened);
        QVERIFY2(!ini.contains("pattern"), ini.constData());
        QVERIFY(loaded.customRules.isEmpty());
    }
    void detectOptionsFromSettings() {
        aa::AppSettings s = aa::AppSettings::defaults();
        s.detectionMode = aa::DetectionMode::OcrRulesOnly;
        const aa::DetectOptions o = aa::detectOptionsFrom(s);
        QVERIFY(!o.useAi);
        QCOMPARE(o.maxSide, 1600);
    }
    void cancelTokenSharedState() {
        aa::CancelToken t;
        const aa::CancelToken copy = t;
        QVERIFY(!copy.isCancelled());
        t.cancel();
        QVERIFY(copy.isCancelled());
    }
};

QTEST_GUILESS_MAIN(TestCommon)
#include "test_common.moc"
