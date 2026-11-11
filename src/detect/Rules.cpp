// Port of python/auto_anonymizer/rules.py: deterministic regex safety net on OCR text.
#include "DetectInternal.h"

namespace aa::detail {

namespace {

struct BuiltinRule {
    const char* category;
    const char* pattern;
    int group;
};

// Same patterns, order and groups as python rules.RULES. QRegularExpression (PCRE2) with
// UseUnicodePropertiesOption gives Python's Unicode semantics for \w, \d, \s and \b.
const BuiltinRule kBuiltinRules[] = {
    {"email", R"([\w.+-]+@[\w-]+(?:\.[\w-]+)+)", 0},
    {"auth_token", R"(\beyJ[\w-]{5,}\.[\w-]{5,}(?:\.[\w-]*)?)", 0},  // JWT
    {"auth_token", R"((?i)\b(?:bearer|basic|token|digest)\s+([\w\-.~+/=]{8,}))", 1},
    {"auth_token",
     R"((?i)\b(?:api[_-]?key|x-api-key|access[_-]?token|refresh[_-]?token|secret|password|passwd|pwd)"
     R"(|client[_-]?secret|session[_-]?id|sessionid|csrf[_-]?token|x-csrf-token|x-xsrf-token))"
     R"([\"']?\s*[:=]\s*[\"']?([^\s\"',;&]{4,}))",
     1},
    // FOO_TOKEN=..., DB_PASSWORD: ..., AWS_SECRET_ACCESS_KEY=...
    {"auth_token",
     R"((?i)\b\w*(?:token|secret|passw(?:or)?d|pwd|api_?key|private_?key|access_?key|auth)\w*)"
     R"([\"']?\s*[:=]\s*[\"']?(?!(?:bearer|basic|digest|negotiate)\b)([^\s\"',;&]{6,}))",
     1},
    // well-known secret formats
    {"auth_token",
     R"(\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_\w{20,}|glpat-[\w-]{20,}|sk-[\w-]{20,})"
     R"(|xox[abposr]-[\w-]{10,}|AKIA[0-9A-Z]{16}|AIza[\w-]{35}|ya29\.[\w-]{20,}))",
     0},
    {"auth_token", R"(-----BEGIN [A-Z ]*PRIVATE KEY-----)", 0},
    // Cookie: a=b; c=d   /  Set-Cookie: a=b; Path=/
    {"cookie", R"((?i)\b(?:set-)?cookie\s*:\s*(.+)$)", 1},
    // Belgian national register number: YY.MM.DD-XXX.CC (separators optional)
    {"national_id", R"(\b\d{2}[.\s]?\d{2}[.\s]?\d{2}[-\s]?\d{3}[.\s]?\d{2}\b)", 0},
    {"bank_account", R"(\b[A-Z]{2}\d{2}(?:\s?[A-Z0-9]{4}){2,7}(?:\s?[A-Z0-9]{1,4})?\b)", 0},
    {"bank_account", R"(\b(?:\d{4}[\s-]?){3}\d{4}\b)", 0},  // card number
    {"phone", R"((?<![\w.])\+?\d{1,3}?[\s./-]?\(?\d{2,4}\)?(?:[\s./-]?\d{2,4}){2,4}(?![\w.]))", 0},
    {"ip_address", R"(\b(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)\b)", 0},
};

// python rules._plausible_phone: 9 to 15 digits.
bool plausiblePhone(const QString& s) {
    int digits = 0;
    for (char32_t c : s.toUcs4())
        if (QChar::isDigit(c)) ++digits;
    return digits >= 9 && digits <= 15;
}

}  // namespace

Rules::Rules(const QVector<CustomRule>& custom) {
    const auto opts = QRegularExpression::UseUnicodePropertiesOption;
    for (const BuiltinRule& r : kBuiltinRules) {
        Rule rule{QString::fromUtf8(r.category), QRegularExpression(QString::fromUtf8(r.pattern), opts),
                  r.group};
        rule.re.optimize();
        rules_.append(rule);
    }
    for (const CustomRule& c : custom) {
        if (c.pattern.isEmpty()) continue;
        QRegularExpression re(c.pattern, opts);
        if (!re.isValid()) {
            warnings_ << QStringLiteral("Custom rule ignored (invalid pattern \"%1\"): %2")
                             .arg(c.pattern, re.errorString());
            continue;
        }
        if (c.group < 0 || c.group > re.captureCount()) {
            warnings_ << QStringLiteral("Custom rule ignored (pattern \"%1\" has no group %2).")
                             .arg(c.pattern)
                             .arg(c.group);
            continue;
        }
        re.optimize();
        const QString cat = c.category.trimmed().isEmpty() ? QStringLiteral("other") : c.category.trimmed();
        rules_.append(Rule{cat, re, c.group});
    }
}

QVector<RuleMatch> Rules::findMatches(const QString& text) const {
    QVector<RuleMatch> hits;
    for (const Rule& rule : rules_) {
        auto it = rule.re.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const qsizetype start = m.capturedStart(rule.group);
            const qsizetype end = m.capturedEnd(rule.group);
            if (start < 0 || end <= start) continue;
            if (rule.category == QLatin1String("phone") && !plausiblePhone(text.mid(start, end - start)))
                continue;
            hits.append(RuleMatch{rule.category, int(start), int(end)});
        }
    }
    return hits;
}

QVector<Box> runRules(const QVector<OcrLine>& lines, const Rules& rules, const InkRefiner* refiner) {
    QVector<Box> boxes;
    for (const OcrLine& l : lines) {
        for (const RuleMatch& m : rules.findMatches(l.text)) {
            const RectF r = refiner ? refiner->span(l, estimateSpanTight(l, toCodePointIndex(l.text, m.start),
                                                                      toCodePointIndex(l.text, m.end)))
                                    : spanToBox(l, m.start, m.end);
            Box b;
            b.x0 = r.x0;
            b.y0 = r.y0;
            b.x1 = r.x1;
            b.y1 = r.y1;
            b.category = m.category;
            b.text = l.text.mid(m.start, m.end - m.start);
            b.source = QStringLiteral("rules");
            b.reason = QStringLiteral("regex match");
            boxes.append(b);
        }
    }
    return boxes;
}

}  // namespace aa::detail
