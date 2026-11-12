// Port of python/auto_anonymizer/rules.py: deterministic regex safety net on OCR text.
#include "DetectInternal.h"

#include <QSet>

#include <algorithm>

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
            hits.append(RuleMatch{rule.category, int(start), int(end), int(m.capturedStart(0)), int(m.capturedEnd(0))});
        }
    }
    return hits;
}

namespace {

// Rules with wrapped values (docs/PLAN.md section 3.23): every match may continue on the
// stacked lines below (extendWrapped), and each pair of stacked lines is also matched as one
// text joined with a line break, keeping only the matches that cross the break.
QVector<Box> runRulesWrapped(const QVector<OcrLine>& lines, const Rules& rules, const InkRefiner* refiner) {
    const WrapLayout layout(lines);
    QVector<Box> boxes;
    QSet<QString> seen;  // the same wrapped value found twice (single line + joined pair)
    auto add = [&](QVector<LinePiece> pieces, const QString& category) {
        pieces = extendWrapped(layout, pieces, category);
        if (pieces.size() > 1) {  // single-line matches stay exactly as without wrapped values
            QString key = category;
            for (const LinePiece& p : pieces) key += QStringLiteral("|%1:%2-%3").arg(p.line).arg(p.start).arg(p.end);
            if (seen.contains(key)) return;
            seen.insert(key);
        }
        QString reason = QStringLiteral("regex match");
        if (pieces.size() > 1) reason += QStringLiteral(" (wrapped over %1 lines)").arg(pieces.size());
        for (const WrappedPart& part : wrappedParts(lines, pieces, refiner)) {
            Box b;
            b.x0 = part.rect.x0;
            b.y0 = part.rect.y0;
            b.x1 = part.rect.x1;
            b.y1 = part.rect.y1;
            b.category = category;
            b.text = part.text;
            b.source = QStringLiteral("rules");
            b.reason = reason;
            boxes.append(b);
        }
    };
    for (int i = 0; i < lines.size(); ++i) {
        const QString& t = lines[i].text;
        for (const RuleMatch& m : rules.findMatches(t))
            add({LinePiece{i, toCodePointIndex(t, m.start), toCodePointIndex(t, m.end)}}, m.category);
    }
    for (int i = 0; i < lines.size(); ++i) {
        const int j = layout.below(i);
        if (j < 0) continue;
        const QString& a = lines[i].text;
        const QString& b = lines[j].text;
        const int lenA = int(a.size());
        for (const RuleMatch& m : rules.findMatches(a + QLatin1Char('\n') + b)) {
            if (!wrapsAcrossLines(m.category)) continue;
            if (m.matchStart >= lenA || m.matchEnd <= lenA) continue;  // does not cross the break
            QVector<LinePiece> pieces;
            if (m.start < lenA) {
                const int e = std::min(m.end, lenA);
                if (!a.mid(m.start, e - m.start).trimmed().isEmpty())
                    pieces << LinePiece{i, toCodePointIndex(a, m.start), toCodePointIndex(a, e)};
            }
            if (m.end > lenA + 1) {
                const int s = std::max(m.start, lenA + 1) - lenA - 1, e = m.end - lenA - 1;
                if (!b.mid(s, e - s).trimmed().isEmpty())
                    pieces << LinePiece{j, toCodePointIndex(b, s), toCodePointIndex(b, e)};
            }
            if (!pieces.isEmpty()) add(pieces, m.category);
        }
    }
    return boxes;
}

}  // namespace

QVector<Box> runRules(const QVector<OcrLine>& lines, const Rules& rules, const InkRefiner* refiner, bool wrappedValues) {
    if (wrappedValues) return runRulesWrapped(lines, rules, refiner);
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
