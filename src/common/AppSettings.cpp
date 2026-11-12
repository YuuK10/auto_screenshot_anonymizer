#include "AppSettings.h"

#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace aa {

const QStringList& sensitiveCategories() {
    static const QStringList list = {
        QStringLiteral("person_name"),  QStringLiteral("national_id"), QStringLiteral("address"),
        QStringLiteral("phone"),        QStringLiteral("email"),       QStringLiteral("date_of_birth"),
        QStringLiteral("bank_account"), QStringLiteral("cookie"),      QStringLiteral("auth_token"),
        QStringLiteral("ip_address"),   QStringLiteral("username"),    QStringLiteral("hostname"),
        QStringLiteral("face"),         QStringLiteral("signature"),   QStringLiteral("qr_code"),
        QStringLiteral("other"),
    };
    return list;
}

QString AppSettings::filePath() {
    // %APPDATA% (Roaming). QStandardPaths::GenericConfigLocation would be %LOCALAPPDATA%.
    QString base = qEnvironmentVariable("APPDATA");
    if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return QDir(base).filePath(QStringLiteral("AutoAnonymizer/settings.ini"));
}

AppSettings AppSettings::defaults() {
    AppSettings s;
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    s.saveFolder = QDir(pictures).filePath(QStringLiteral("AutoAnonymizer"));
    s.enabledCategories = sensitiveCategories();
    return s;
}

namespace {
QString styleToString(RedactionStyle s) {
    return s == RedactionStyle::SolidBox ? QStringLiteral("box") : QStringLiteral("pixelate");
}
RedactionStyle styleFromString(const QString& s, RedactionStyle def) {
    if (s == QLatin1String("box")) return RedactionStyle::SolidBox;
    if (s == QLatin1String("pixelate")) return RedactionStyle::Pixelate;
    return def;
}
QString modeToString(DetectionMode m) {
    return m == DetectionMode::OcrRulesOnly ? QStringLiteral("ocr_rules") : QStringLiteral("ollama");
}
DetectionMode modeFromString(const QString& s, DetectionMode def) {
    if (s == QLatin1String("ocr_rules")) return DetectionMode::OcrRulesOnly;
    if (s == QLatin1String("ollama")) return DetectionMode::Ollama;
    return def;
}
}  // namespace

AppSettings AppSettings::load() {
    AppSettings s = defaults();
    QSettings q(filePath(), QSettings::IniFormat);

    auto b = [&](const char* k, bool def) { return q.value(QLatin1String(k), def).toBool(); };
    auto i = [&](const char* k, int def) { return q.value(QLatin1String(k), def).toInt(); };
    auto str = [&](const char* k, const QString& def) { return q.value(QLatin1String(k), def).toString(); };
    auto col = [&](const char* k, const QColor& def) {
        const QColor c(q.value(QLatin1String(k), def.name()).toString());
        return c.isValid() ? c : def;
    };

    s.startWithWindows = b("app/startWithWindows", s.startWithWindows);
    s.closeEditorAfterCopyOrSave = b("app/closeEditorAfterCopyOrSave", s.closeEditorAfterCopyOrSave);
    s.autoAnalyzeAfterCapture = b("app/autoAnalyzeAfterCapture", s.autoAnalyzeAfterCapture);
    s.firstRunDone = b("app/firstRunDone", s.firstRunDone);

    s.hotkeyRegion = str("hotkeys/region", s.hotkeyRegion);
    s.hotkeyFullScreen = str("hotkeys/fullScreen", s.hotkeyFullScreen);
    s.hotkeyAllMonitors = str("hotkeys/allMonitors", s.hotkeyAllMonitors);

    s.showMagnifier = b("capture/showMagnifier", s.showMagnifier);
    s.arrowKeysMoveCursor = b("capture/arrowKeysMoveCursor", s.arrowKeysMoveCursor);

    s.saveFolder = str("output/saveFolder", s.saveFolder);
    s.filenamePattern = str("output/filenamePattern", s.filenamePattern);
    s.defaultFormat = str("output/defaultFormat", s.defaultFormat);
    s.jpgQuality = std::clamp(i("output/jpgQuality", s.jpgQuality), 1, 100);

    s.strokeColor = col("editor/strokeColor", s.strokeColor);
    s.fillColor = col("editor/fillColor", s.fillColor);
    s.lineWidth = std::max(1, i("editor/lineWidth", s.lineWidth));
    s.fontFamily = str("editor/fontFamily", s.fontFamily);
    s.fontSize = std::max(4, i("editor/fontSize", s.fontSize));
    s.redactionStyle = styleFromString(str("editor/redactionStyle", styleToString(s.redactionStyle)),
                                       s.redactionStyle);
    s.editorMagnifier = b("editor/showMagnifier", s.editorMagnifier);

    s.detectionMode = modeFromString(str("detection/mode", modeToString(s.detectionMode)), s.detectionMode);
    s.ollamaHost = str("detection/ollamaHost", s.ollamaHost);
    s.ollamaModel = str("detection/ollamaModel", s.ollamaModel);
    s.think = b("detection/think", s.think);
    s.timeoutSec = std::max(1, i("detection/timeoutSec", s.timeoutSec));
    s.maxSide = std::max(256, i("detection/maxSide", s.maxSide));
    if (q.contains(QStringLiteral("detection/enabledCategories")))
        s.enabledCategories = q.value(QStringLiteral("detection/enabledCategories")).toStringList();
    s.padding = std::max(0, i("detection/padding", s.padding));
    s.tightBoxes = b("detection/tightBoxes", s.tightBoxes);
    s.wrappedValues = b("detection/wrappedValues", s.wrappedValues);
    s.pixelSize = std::max(2, i("detection/pixelSize", s.pixelSize));
    s.boxColor = col("detection/boxColor", s.boxColor);

    const int n = q.beginReadArray(QStringLiteral("customRules"));
    for (int k = 0; k < n; ++k) {
        q.setArrayIndex(k);
        CustomRule r;
        r.pattern = q.value(QStringLiteral("pattern")).toString();
        r.category = q.value(QStringLiteral("category"), r.category).toString();
        r.group = q.value(QStringLiteral("group"), 0).toInt();
        if (!r.pattern.isEmpty()) s.customRules.append(r);
    }
    q.endArray();
    return s;
}

void AppSettings::save() const {
    QDir().mkpath(QFileInfo(filePath()).absolutePath());
    QSettings q(filePath(), QSettings::IniFormat);

    q.setValue(QStringLiteral("app/startWithWindows"), startWithWindows);
    q.setValue(QStringLiteral("app/closeEditorAfterCopyOrSave"), closeEditorAfterCopyOrSave);
    q.setValue(QStringLiteral("app/autoAnalyzeAfterCapture"), autoAnalyzeAfterCapture);
    q.setValue(QStringLiteral("app/firstRunDone"), firstRunDone);

    q.setValue(QStringLiteral("hotkeys/region"), hotkeyRegion);
    q.setValue(QStringLiteral("hotkeys/fullScreen"), hotkeyFullScreen);
    q.setValue(QStringLiteral("hotkeys/allMonitors"), hotkeyAllMonitors);

    q.setValue(QStringLiteral("capture/showMagnifier"), showMagnifier);
    q.setValue(QStringLiteral("capture/arrowKeysMoveCursor"), arrowKeysMoveCursor);

    q.setValue(QStringLiteral("output/saveFolder"), saveFolder);
    q.setValue(QStringLiteral("output/filenamePattern"), filenamePattern);
    q.setValue(QStringLiteral("output/defaultFormat"), defaultFormat);
    q.setValue(QStringLiteral("output/jpgQuality"), jpgQuality);

    q.setValue(QStringLiteral("editor/strokeColor"), strokeColor.name(QColor::HexArgb));
    q.setValue(QStringLiteral("editor/fillColor"), fillColor.name(QColor::HexArgb));
    q.setValue(QStringLiteral("editor/lineWidth"), lineWidth);
    q.setValue(QStringLiteral("editor/fontFamily"), fontFamily);
    q.setValue(QStringLiteral("editor/fontSize"), fontSize);
    q.setValue(QStringLiteral("editor/redactionStyle"), styleToString(redactionStyle));
    q.setValue(QStringLiteral("editor/showMagnifier"), editorMagnifier);

    q.setValue(QStringLiteral("detection/mode"), modeToString(detectionMode));
    q.setValue(QStringLiteral("detection/ollamaHost"), ollamaHost);
    q.setValue(QStringLiteral("detection/ollamaModel"), ollamaModel);
    q.setValue(QStringLiteral("detection/think"), think);
    q.setValue(QStringLiteral("detection/timeoutSec"), timeoutSec);
    q.setValue(QStringLiteral("detection/maxSide"), maxSide);
    q.setValue(QStringLiteral("detection/enabledCategories"), enabledCategories);
    q.setValue(QStringLiteral("detection/padding"), padding);
    q.setValue(QStringLiteral("detection/tightBoxes"), tightBoxes);
    q.setValue(QStringLiteral("detection/wrappedValues"), wrappedValues);
    q.setValue(QStringLiteral("detection/pixelSize"), pixelSize);
    q.setValue(QStringLiteral("detection/boxColor"), boxColor.name(QColor::HexArgb));

    // Drop the old entries first: a shorter array would otherwise leave stale rows in the file.
    q.remove(QStringLiteral("customRules"));
    q.beginWriteArray(QStringLiteral("customRules"), int(customRules.size()));
    for (int k = 0; k < customRules.size(); ++k) {
        q.setArrayIndex(k);
        q.setValue(QStringLiteral("pattern"), customRules[k].pattern);
        q.setValue(QStringLiteral("category"), customRules[k].category);
        q.setValue(QStringLiteral("group"), customRules[k].group);
    }
    q.endArray();
}

}  // namespace aa
