// Values wrapped over several OCR lines (DetectOptions::wrappedValues, docs/PLAN.md section
// 3.22): rules across stacked lines, AI findings with "end_line_id" or wrapped text, and the
// two rectangles of a wrapped value (first line, then the other lines).
#include "DetectInternal.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QtTest>

using namespace aa;
using namespace aa::detail;

namespace {

// Monospaced synthetic layout: 10 px per character, 20 px tall lines, 28 px line pitch.
constexpr double kCharW = 10, kLineH = 20, kPitch = 28, kTop = 10;

double rowTop(int row) { return kTop + row * kPitch; }

OcrLine line(int id, const QString& text, int row, int startChar = 0) {
    OcrLine l;
    l.id = id;
    l.text = text;
    l.x0 = startChar * kCharW;
    l.y0 = rowTop(row);
    l.x1 = l.x0 + text.size() * kCharW;
    l.y1 = l.y0 + kLineH;
    int i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i].isSpace()) ++i;
        const int s = i;
        while (i < text.size() && !text[i].isSpace()) ++i;
        if (i > s) {
            Word w;
            w.text = text.mid(s, i - s);
            w.x0 = l.x0 + s * kCharW;
            w.x1 = l.x0 + i * kCharW;
            w.y0 = l.y0;
            w.y1 = l.y1;
            l.words << w;
        }
    }
    return l;
}

QVector<Box> boxesOf(const QVector<Box>& boxes, const QString& category) {
    QVector<Box> out;
    for (const Box& b : boxes)
        if (b.category == category) out << b;
    return out;
}

QJsonObject answer(const QJsonArray& findings) {
    return QJsonObject{{QStringLiteral("findings"), findings}, {QStringLiteral("regions"), QJsonArray()}};
}

// The token of tokenLines(): 20 + 40 + 6 characters over three rows.
const QString kTokenA = QStringLiteral("abcdefghij0123456789");
const QString kTokenB = QStringLiteral("KLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwx");
const QString kTokenC = QStringLiteral("yz0123");

// "Authorization: Bearer <token>" cut by the window width (40 characters per row).
QVector<OcrLine> tokenLines() {
    return {line(0, QStringLiteral("Authorization: Bearer ") + kTokenA.left(18), 0),
            line(1, kTokenA.mid(18) + kTokenB.left(38), 1),
            line(2, kTokenB.mid(38) + kTokenC, 2),
            line(3, QStringLiteral("Accept: */*"), 3)};
}

QString fullToken() { return kTokenA + kTokenB + kTokenC; }

// Checks the two rectangles of the token of tokenLines().
void verifyTokenBoxes(const QVector<Box>& boxes) {
    QCOMPARE(boxes.size(), 2);
    // first line: from the token start ("Authorization: Bearer " = 22 characters) to the end
    QCOMPARE(boxes[0].x0, 22 * kCharW);
    QCOMPARE(boxes[0].x1, 40 * kCharW);
    QCOMPARE(boxes[0].y0, rowTop(0));
    QCOMPARE(boxes[0].y1, rowTop(0) + kLineH);
    QCOMPARE(boxes[0].text, kTokenA.left(18));
    // other lines: rows 1 and 2, full width of row 1
    QCOMPARE(boxes[1].x0, 0.0);
    QCOMPARE(boxes[1].x1, 40 * kCharW);
    QCOMPARE(boxes[1].y0, rowTop(1));
    QCOMPARE(boxes[1].y1, rowTop(2) + kLineH);
    QCOMPARE(boxes[1].text, kTokenA.mid(18) + kTokenB + kTokenC);
}

}  // namespace

class TestWrapped : public QObject {
    Q_OBJECT
private slots:
    void layoutFindsStackedLines() {
        const QVector<OcrLine> lines = tokenLines();
        const WrapLayout layout(lines);
        QCOMPARE(layout.below(0), 1);
        QCOMPARE(layout.below(1), 2);
        QCOMPARE(layout.below(2), 3);
        QCOMPARE(layout.below(3), -1);
        QCOMPARE(layout.above(1), 0);
        QVERIFY(layout.atWrapEdge(0));
        QVERIFY(layout.atWrapEdge(1));
        QVERIFY(!layout.atWrapEdge(2));
        QCOMPARE(layout.range(0, 2), (QVector<int>{0, 1, 2}));
        QVERIFY(layout.range(2, 0).isEmpty());
    }

    void notStackedWhenFarOrRight() {
        QVERIFY(linesStacked(line(0, QStringLiteral("aaaa"), 0), line(1, QStringLiteral("bbbb"), 1)));
        QVERIFY(!linesStacked(line(0, QStringLiteral("aaaa"), 0), line(1, QStringLiteral("bbbb"), 3)));  // gap
        QVERIFY(!linesStacked(line(0, QStringLiteral("aaaa"), 0), line(1, QStringLiteral("bbbb"), 0)));  // same row
        // starts far to the right of the line above (another column)
        QVERIFY(!linesStacked(line(0, QStringLiteral("aaaaaaaaaaaaaaaa"), 0), line(1, QStringLiteral("bbbb"), 1, 10)));
    }

    void rulesBearerOnPreviousLine() {
        const QString token = QStringLiteral("eyJhbGciOiJIUzI1NiJ9xyzABCDEFGH");
        const QVector<OcrLine> lines = {line(0, QStringLiteral("Authorization: Bearer"), 0), line(1, token, 1),
                                        line(2, QStringLiteral("Accept: */*"), 2)};
        // Python parity: the token alone matches no rule
        QVERIFY(boxesOf(runRules(lines, Rules()), QStringLiteral("auth_token")).isEmpty());
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("auth_token"));
        QCOMPARE(boxes.size(), 1);
        QCOMPARE(boxes[0].text, token);
        QCOMPARE(boxes[0].x0, 0.0);
        QCOMPARE(boxes[0].x1, token.size() * kCharW);
        QCOMPARE(boxes[0].y0, rowTop(1));
        QCOMPARE(boxes[0].y1, rowTop(1) + kLineH);
    }

    void rulesTokenWrappedOverThreeLines() {
        const QVector<OcrLine> lines = tokenLines();
        const QVector<Box> parity = boxesOf(runRules(lines, Rules()), QStringLiteral("auth_token"));
        QCOMPARE(parity.size(), 1);  // first line only
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("auth_token"));
        verifyTokenBoxes(boxes);
        QVERIFY(boxes[0].reason.contains(QLatin1String("wrapped over 3 lines")));
        QCOMPARE(boxes[0].source, QStringLiteral("rules"));
    }

    void rulesValueOnShortLineDoesNotContinue() {
        const QVector<OcrLine> lines = {line(0, QStringLiteral("password=hunter2secret"), 0),
                                        line(1, QStringLiteral("this is the next line of ordinary text"), 1)};
        // two built-in rules match it: same boxes as without wrapped values, on the first line only
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("auth_token"));
        QCOMPARE(boxes.size(), boxesOf(runRules(lines, Rules()), QStringLiteral("auth_token")).size());
        QVERIFY(!boxes.isEmpty());
        for (const Box& b : boxes) {
            QCOMPARE(b.text, QStringLiteral("hunter2secret"));
            QCOMPARE(b.y1, rowTop(0) + kLineH);
        }
    }

    void rulesStopBeforeNextHeaderName() {
        const QVector<OcrLine> lines = {line(0, QStringLiteral("X-Api-Key: abcdefgh12345678"), 0),
                                        line(1, QStringLiteral("X-Csrf-Token: zyxwvuts9876"), 1)};
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("auth_token"));
        QCOMPARE(boxes.size(), boxesOf(runRules(lines, Rules()), QStringLiteral("auth_token")).size());
        for (const Box& b : boxes) {
            QVERIFY2(b.y1 - b.y0 <= kLineH, qPrintable(b.text));
            QVERIFY(!b.reason.contains(QLatin1String("wrapped")));
        }
    }

    void rulesCookieContinuesOnWholeLine() {
        const QVector<OcrLine> lines = {line(0, QStringLiteral("Cookie: session=abcdef0123456789; theme=dark;"), 0),
                                        line(1, QStringLiteral("lang=en-US; tracking=xyz"), 1),
                                        line(2, QStringLiteral("Host: example.com"), 2)};
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("cookie"));
        QCOMPARE(boxes.size(), 2);
        QCOMPARE(boxes[0].text, QStringLiteral("session=abcdef0123456789; theme=dark;"));
        QCOMPARE(boxes[1].text, QStringLiteral("lang=en-US; tracking=xyz"));
        QCOMPARE(boxes[1].y1, rowTop(1) + kLineH);
    }

    void rulesNoContinuationInLabelValueColumn() {
        // contact card: the e-mail is the widest value of its column, the date below is not its tail
        const QVector<OcrLine> lines = {line(0, QStringLiteral("02 512 34 56"), 0, 9),
                                        line(1, QStringLiteral("m.vandenberghe@example.org"), 1, 10),
                                        line(2, QStringLiteral("14/03/1979"), 2, 10)};
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("email"));
        QCOMPARE(boxes.size(), 1);
        QCOMPARE(boxes[0].text, QStringLiteral("m.vandenberghe@example.org"));
    }

    void rulesNoContinuationIntoGluedWord() {
        // terminal: the token ends the widest line, the next prompt starts with "jdoe@"
        const QVector<OcrLine> lines = {
            line(0, QStringLiteral("$ export GITHUB_TOKEN=ghp_9fK2mQx7LpA0zR4tYb8NcV1wE6sD3hJ5uI0o"), 0),
            line(1, QStringLiteral("jdoe@devbox:~$ ssh admin@10.42.8.15"), 1)};
        const QVector<Box> boxes = boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("auth_token"));
        QVERIFY(!boxes.isEmpty());
        for (const Box& b : boxes) {
            QVERIFY2(b.text.startsWith(QLatin1String("ghp_")), qPrintable(b.text));
            QCOMPARE(b.y1, rowTop(0) + kLineH);
        }
    }

    void rulesPhoneNotJoinedAcrossLines() {
        const QVector<OcrLine> lines = {line(0, QStringLiteral("Call +32 470"), 0), line(1, QStringLiteral("12 34 56"), 1)};
        QVERIFY(boxesOf(runRules(lines, Rules(), nullptr, true), QStringLiteral("phone")).isEmpty());
    }

    void rulesSingleLineUnchanged() {
        const QVector<OcrLine> lines = {line(0, QStringLiteral("Mail: john.doe@example.com today"), 0),
                                        line(1, QStringLiteral("IP 10.1.2.3 and token abcdefgh1234"), 1)};
        const QVector<Box> off = runRules(lines, Rules());
        const QVector<Box> on = runRules(lines, Rules(), nullptr, true);
        QCOMPARE(on.size(), off.size());
        for (int i = 0; i < off.size(); ++i) {
            QCOMPARE(on[i].category, off[i].category);
            QCOMPARE(on[i].text, off[i].text);
            QCOMPARE(on[i].x0, off[i].x0);
            QCOMPARE(on[i].x1, off[i].x1);
            QCOMPARE(on[i].y0, off[i].y0);
            QCOMPARE(on[i].y1, off[i].y1);
        }
    }

    void aiEndLineId() {
        const QVector<OcrLine> lines = tokenLines();
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("end_line_id"), 2},
                                                     {QStringLiteral("text"), fullToken()},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> parity;
        QCOMPARE(mapModelAnswer(data, lines, 1000, 1000, parity), 1);
        QCOMPARE(parity.size(), 1);  // Python: whole first line only
        QVERIFY(parity[0].reason.contains(QLatin1String("whole line")));
        QVector<Box> boxes;
        QCOMPARE(mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true), 1);
        verifyTokenBoxes(boxes);
        QCOMPARE(boxes[0].source, QStringLiteral("ai"));
    }

    void aiWrappedTextWithoutEndLineId() {
        const QVector<OcrLine> lines = tokenLines();
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("text"), fullToken()},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> boxes;
        mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true);
        verifyTokenBoxes(boxes);
    }

    void aiWrappedTextWithWrongLineId() {
        QVector<OcrLine> lines = tokenLines();
        lines << line(4, QStringLiteral("unrelated footer"), 12);
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 4},
                                                     {QStringLiteral("text"), fullToken()},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> boxes;
        mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true);
        verifyTokenBoxes(boxes);
    }

    void aiFirstLinePartOnlyContinues() {
        const QVector<OcrLine> lines = tokenLines();
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("text"), kTokenA.left(18)},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> boxes;
        mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true);
        verifyTokenBoxes(boxes);
    }

    void aiOcrErrorsInWrappedValue() {
        const QVector<OcrLine> lines = tokenLines();
        QString text = fullToken();
        text[30] = QLatin1Char('#');  // two misread characters
        text[50] = QLatin1Char('#');
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("end_line_id"), 2},
                                                     {QStringLiteral("text"), text},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> boxes;
        mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true);
        verifyTokenBoxes(boxes);
    }

    void aiEndLineIdWithWrongTextCoversRange() {
        const QVector<OcrLine> lines = tokenLines();
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("end_line_id"), 2},
                                                     {QStringLiteral("text"), QStringLiteral("something the OCR never read")},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> boxes;
        QCOMPARE(mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true), 1);
        QCOMPARE(boxes.size(), 2);
        QCOMPARE(boxes[0].x0, 0.0);  // whole first line
        QCOMPARE(boxes[0].y1, rowTop(0) + kLineH);
        QCOMPARE(boxes[1].y0, rowTop(1));
        QCOMPARE(boxes[1].y1, rowTop(2) + kLineH);
        QVERIFY(boxes[1].reason.contains(QLatin1String("whole lines")));
    }

    void aiEndLineIdOutsideStackIgnored() {
        QVector<OcrLine> lines = tokenLines();
        lines << line(4, QStringLiteral("far away"), 12);
        // the range 0..4 is not stacked: the text search decides, and nothing below row 2 is covered
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("end_line_id"), 4},
                                                     {QStringLiteral("text"), fullToken()},
                                                     {QStringLiteral("category"), QStringLiteral("auth_token")}}});
        QVector<Box> boxes;
        mapModelAnswer(data, lines, 1000, 1000, boxes, nullptr, true);
        verifyTokenBoxes(boxes);
    }

    void aiSingleLineValueUnchanged() {
        const QVector<OcrLine> lines = {line(0, QStringLiteral("Name: John Smith"), 0),
                                        line(1, QStringLiteral("Phone: +32 470 12 34 56 and more text"), 1)};
        const QJsonObject data = answer({QJsonObject{{QStringLiteral("line_id"), 0},
                                                     {QStringLiteral("text"), QStringLiteral("John Smith")},
                                                     {QStringLiteral("category"), QStringLiteral("person_name")}}});
        QVector<Box> off, on;
        mapModelAnswer(data, lines, 1000, 1000, off);
        mapModelAnswer(data, lines, 1000, 1000, on, nullptr, true);
        QCOMPARE(on.size(), off.size());
        for (int i = 0; i < off.size(); ++i) {
            QCOMPARE(on[i].text, off[i].text);
            QCOMPARE(on[i].x0, off[i].x0);
            QCOMPARE(on[i].x1, off[i].x1);
            QCOMPARE(on[i].y1, off[i].y1);
        }
    }

    void promptAndSchema() {
        const QVector<OcrLine> lines = tokenLines();
        QVERIFY(!buildPrompt(&lines).contains(QLatin1String("end_line_id")));
        const QString prompt = buildPrompt(&lines, {}, true);
        QVERIFY(prompt.contains(QLatin1String("\"end_line_id\" = its last line")));
        QVERIFY(prompt.contains(QLatin1String("report each occurrence. If ONE value is wrapped")));
        QVERIFY(!buildSchemaJson(true).contains("end_line_id"));
        const QJsonObject schema = QJsonDocument::fromJson(buildSchemaJson(true, true)).object();
        const QJsonObject finding = schema[QStringLiteral("properties")].toObject()[QStringLiteral("findings")]
                                        .toObject()[QStringLiteral("items")].toObject();
        QVERIFY(finding[QStringLiteral("properties")].toObject().contains(QStringLiteral("end_line_id")));
        QVERIFY(!finding[QStringLiteral("required")].toArray().contains(QStringLiteral("end_line_id")));
        QCOMPARE(buildSchemaJson(false, true), buildSchemaJson(false));
    }
};

QTEST_GUILESS_MAIN(TestWrapped)
#include "test_wrapped.moc"
