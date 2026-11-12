// Ports of the string helpers of python/auto_anonymizer/detect.py and ocr.py:
// _find_spans (with a difflib.SequenceMatcher equivalent), _parse_json, _norm_category,
// _word_spans / span_to_box.
#include "DetectInternal.h"

#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

namespace aa::detail {

// ------------------------------------------------------------------ Unicode helpers

int toCodePointIndex(const QString& s, int utf16Index) {
    int cp = 0;
    const int n = std::min<int>(utf16Index, int(s.size()));
    for (int i = 0; i < n; ++i) {
        if (s.at(i).isHighSurrogate() && i + 1 < s.size() && s.at(i + 1).isLowSurrogate()) ++i;
        ++cp;
    }
    return cp + std::max(0, utf16Index - n);
}

int toUtf16Index(const QString& s, int codePointIndex) {
    int i = 0, cp = 0;
    while (cp < codePointIndex && i < s.size()) {
        if (s.at(i).isHighSurrogate() && i + 1 < s.size() && s.at(i + 1).isLowSurrogate()) ++i;
        ++i;
        ++cp;
    }
    return i + (codePointIndex - cp);
}

bool pyIsSpace(char32_t c) {
    // Python str.isspace(): bidirectional class WS, B or S, or category Zs.
    if ((c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x1F) || c == 0x20 || c == 0x85) return true;
    return QChar::isSpace(c);
}

namespace {

std::u32string toU32(const QString& s) {
    const QList<uint> v = s.toUcs4();
    return std::u32string(v.begin(), v.end());
}

QString fromU32(const std::u32string& s) {
    return QString::fromUcs4(s.data(), qsizetype(s.size()));
}

std::u32string pyLower(const std::u32string& s) { return toU32(fromU32(s).toLower()); }

std::u32string pyStrip(const std::u32string& s) {
    size_t b = 0, e = s.size();
    while (b < e && pyIsSpace(s[b])) ++b;
    while (e > b && pyIsSpace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

QString pyStrip(const QString& s) { return fromU32(pyStrip(toU32(s))); }

// Python str.find(sub, start).
long long pyFind(const std::u32string& hay, const std::u32string& sub, size_t pos) {
    if (pos > hay.size()) return -1;
    const size_t i = hay.find(sub, pos);
    return i == std::u32string::npos ? -1 : (long long)i;
}

}  // namespace

// ------------------------------------------------------------------ SequenceMatcher

namespace {

struct Matcher {
    const std::u32string& a;
    const std::u32string& b;
    std::map<char32_t, std::vector<int>> b2j;

    Matcher(const std::u32string& a_, const std::u32string& b_) : a(a_), b(b_) {
        for (int j = 0; j < int(b.size()); ++j) b2j[b[j]].push_back(j);
    }

    // difflib.SequenceMatcher.find_longest_match with no junk (autojunk=False, isjunk=None).
    MatchBlock findLongestMatch(int alo, int ahi, int blo, int bhi) const {
        int besti = alo, bestj = blo, bestsize = 0;
        std::map<int, int> j2len;
        for (int i = alo; i < ahi; ++i) {
            std::map<int, int> newj2len;
            const auto it = b2j.find(a[i]);
            if (it != b2j.end()) {
                for (int j : it->second) {
                    if (j < blo) continue;
                    if (j >= bhi) break;
                    const auto prev = j2len.find(j - 1);
                    const int k = (prev == j2len.end() ? 0 : prev->second) + 1;
                    newj2len[j] = k;
                    if (k > bestsize) {
                        besti = i - k + 1;
                        bestj = j - k + 1;
                        bestsize = k;
                    }
                }
            }
            j2len.swap(newj2len);
        }
        while (besti > alo && bestj > blo && a[besti - 1] == b[bestj - 1]) {
            --besti;
            --bestj;
            ++bestsize;
        }
        while (besti + bestsize < ahi && bestj + bestsize < bhi && a[besti + bestsize] == b[bestj + bestsize])
            ++bestsize;
        return {besti, bestj, bestsize};
    }
};

}  // namespace

QVector<MatchBlock> matchingBlocks(const std::u32string& a, const std::u32string& b) {
    const Matcher m(a, b);
    const int la = int(a.size()), lb = int(b.size());
    struct Range {
        int alo, ahi, blo, bhi;
    };
    std::vector<Range> queue{{0, la, 0, lb}};
    std::vector<MatchBlock> blocks;
    while (!queue.empty()) {
        const Range r = queue.back();
        queue.pop_back();
        const MatchBlock x = m.findLongestMatch(r.alo, r.ahi, r.blo, r.bhi);
        if (x.size) {
            blocks.push_back(x);
            if (r.alo < x.a && r.blo < x.b) queue.push_back({r.alo, x.a, r.blo, x.b});
            if (x.a + x.size < r.ahi && x.b + x.size < r.bhi)
                queue.push_back({x.a + x.size, r.ahi, x.b + x.size, r.bhi});
        }
    }
    std::sort(blocks.begin(), blocks.end(), [](const MatchBlock& p, const MatchBlock& q) {
        if (p.a != q.a) return p.a < q.a;
        if (p.b != q.b) return p.b < q.b;
        return p.size < q.size;
    });
    QVector<MatchBlock> out;
    int i1 = 0, j1 = 0, k1 = 0;
    for (const MatchBlock& x : blocks) {
        if (i1 + k1 == x.a && j1 + k1 == x.b) {
            k1 += x.size;
        } else {
            if (k1) out.append({i1, j1, k1});
            i1 = x.a;
            j1 = x.b;
            k1 = x.size;
        }
    }
    if (k1) out.append({i1, j1, k1});
    out.append({la, lb, 0});
    return out;
}

// ------------------------------------------------------------------ _find_spans

QVector<QPair<int, int>> findSpansCp(const std::u32string& lineText, const std::u32string& needle) {
    QVector<QPair<int, int>> spans;
    if (needle.empty()) return spans;
    const std::u32string hay = pyLower(lineText);
    const std::u32string ndl = pyStrip(pyLower(needle));
    size_t pos = 0;
    while (!ndl.empty()) {
        const long long i = pyFind(hay, ndl, pos);
        if (i < 0) break;
        spans.append({int(i), int(i + ndl.size())});
        pos = size_t(i) + ndl.size();
    }
    if (!spans.isEmpty()) return spans;

    // whitespace-insensitive: compare with spaces removed, map back to indices
    std::vector<int> idxMap;
    std::u32string compactH, compactN;
    for (int i = 0; i < int(hay.size()); ++i) {
        if (!pyIsSpace(hay[i])) {
            idxMap.push_back(i);
            compactH.push_back(hay[i]);
        }
    }
    for (char32_t c : ndl)
        if (!pyIsSpace(c)) compactN.push_back(c);
    if (!compactN.empty()) {
        const long long i = pyFind(compactH, compactN, 0);
        if (i >= 0) {
            spans.append({idxMap[size_t(i)], idxMap[size_t(i) + compactN.size() - 1] + 1});
            return spans;
        }
    }

    // fuzzy: longest matching block, accepted when it covers most of the needle
    if (ndl.empty()) return spans;  // python would divide by zero here; never reached in practice
    QVector<MatchBlock> blocks;
    for (const MatchBlock& b : matchingBlocks(hay, ndl))
        if (b.size > 0) blocks.append(b);
    if (!blocks.isEmpty()) {
        const MatchBlock first = blocks.first(), last = blocks.last();
        int matched = 0;
        for (const MatchBlock& b : blocks) matched += b.size;
        const int start = first.a - first.b;
        const int end = last.a + (int(ndl.size()) - last.b);
        if (double(matched) / double(ndl.size()) >= 0.7)
            spans.append({std::max(0, start), std::min(int(hay.size()), end)});
    }
    return spans;
}

QVector<QPair<int, int>> findSpans(const QString& lineText, const QString& needle) {
    QVector<QPair<int, int>> out;
    for (const auto& s : findSpansCp(toU32(lineText), toU32(needle)))
        out.append({toUtf16Index(lineText, s.first), toUtf16Index(lineText, s.second)});
    return out;
}

// ------------------------------------------------------------------ _parse_json

bool parseJson(const QString& text, QJsonObject* out, QString* error) {
    QString t = pyStrip(text);
    static const QRegularExpression fences(QStringLiteral("^```(?:json)?\\s*|\\s*```$"),
                                           QRegularExpression::UseUnicodePropertiesOption);
    t.replace(fences, QString());
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(t.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        static const QRegularExpression braces(QStringLiteral("\\{.*\\}"),
                                               QRegularExpression::DotMatchesEverythingOption);
        const QRegularExpressionMatch m = braces.match(t);
        if (!m.hasMatch()) {
            if (error) *error = pe.errorString();
            return false;
        }
        doc = QJsonDocument::fromJson(m.captured(0).toUtf8(), &pe);
        if (pe.error != QJsonParseError::NoError) {
            if (error) *error = pe.errorString();
            return false;
        }
    }
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("JSON root is not an object");
        return false;
    }
    if (out) *out = doc.object();
    return true;
}

// ------------------------------------------------------------------ _norm_category

QString normCategory(const QString& in) {
    QString c = in.isEmpty() ? QStringLiteral("other") : in;
    c = pyStrip(c).toLower().replace(QLatin1Char(' '), QLatin1Char('_')).replace(QLatin1Char('-'), QLatin1Char('_'));
    if (sensitiveCategories().contains(c)) return c;
    return c.isEmpty() ? QStringLiteral("other") : c;
}

// ------------------------------------------------------------------ ocr.span_to_box

namespace {

// x position of the code point boundary `k` (0..wl) inside word `w` of `wl` code points.
// tight = use the CTC character centers when they are complete (midpoint between the centers
// of the characters on both sides; word edges for k == 0 and k == wl), else the ratio.
double wordEdge(const Word& w, int k, int wl, bool tight) {
    if (tight && w.charCenters.size() == wl && k > 0 && k < wl) {
        const double a = w.charCenters[k - 1], b = w.charCenters[k];
        if (b >= a) return std::min(std::max((a + b) / 2, w.x0), w.x1);
    }
    return w.x0 + (w.x1 - w.x0) * k / wl;
}

RectF spanToBoxImpl(const OcrLine& line, int start, int end, bool tight, SpanEstimate* info = nullptr) {
    const std::u32string text = toU32(line.text);
    const int n = std::max(1, int(text.size()));
    start = std::max(0, start);
    end = std::min(n, end);

    // _word_spans: locate each OCR word inside the line text
    struct Span {
        int s, e;
        const Word* w;
    };
    std::vector<Span> spans;
    size_t pos = 0;
    for (const Word& w : line.words) {
        if (w.text.isEmpty()) continue;
        const std::u32string wt = toU32(w.text);
        long long idx = pyFind(text, wt, pos);
        if (idx < 0) idx = pyFind(text, pyStrip(wt), pos);
        if (idx < 0) continue;
        spans.push_back({int(idx), int(idx + wt.size()), &w});
        pos = size_t(idx) + wt.size();
    }

    bool any = false;
    bool complete = true;  // every touched word has its CTC character centers
    RectF r;
    for (const Span& sp : spans) {
        if (sp.e <= start || sp.s >= end) continue;
        // partial word: interpolate inside the word box by character ratio
        const int wl = std::max(1, sp.e - sp.s);
        const int cs = std::max(start, sp.s), ce = std::min(end, sp.e);
        const Word& w = *sp.w;
        if (info) {
            const bool hasCenters = w.charCenters.size() == wl;
            complete = complete && hasCenters;
            if (hasCenters) {
                if (!any) info->firstCenter = w.charCenters[cs - sp.s];
                info->lastCenter = w.charCenters[ce - 1 - sp.s];
            }
        }
        const double px0 = wordEdge(w, cs - sp.s, wl, tight);
        const double px1 = wordEdge(w, ce - sp.s, wl, tight);
        if (!any) {
            r = {px0, w.y0, px1, w.y1};
            any = true;
        } else {
            r.x0 = std::min(r.x0, px0);
            r.y0 = std::min(r.y0, w.y0);
            r.x1 = std::max(r.x1, px1);
            r.y1 = std::max(r.y1, w.y1);
        }
    }
    if (any) {
        if (info) info->trusted = tight && complete;
        return r;
    }
    if (info) info->trusted = false;
    // fallback: interpolate along the full line
    const double px0 = line.x0 + (line.x1 - line.x0) * start / n;
    const double px1 = line.x0 + (line.x1 - line.x0) * end / n;
    return {px0, line.y0, px1, line.y1};
}

}  // namespace

RectF spanToBoxCp(const OcrLine& line, int start, int end) { return spanToBoxImpl(line, start, end, false); }

RectF spanToBoxTight(const OcrLine& line, int start, int end) { return spanToBoxImpl(line, start, end, true); }

SpanEstimate estimateSpanTight(const OcrLine& line, int start, int end) {
    SpanEstimate e;
    e.box = spanToBoxImpl(line, start, end, true, &e);
    return e;
}

RectF spanToBox(const OcrLine& line, int start, int end) {
    return spanToBoxCp(line, toCodePointIndex(line.text, start), toCodePointIndex(line.text, end));
}

// ------------------------------------------------------------------ detect() mapping

namespace {

// Python str() of a JSON value as json.loads would have produced it.
QString pyStr(const QJsonValue& v) {
    switch (v.type()) {
    case QJsonValue::String: return v.toString();
    case QJsonValue::Null: return QStringLiteral("None");
    case QJsonValue::Bool: return v.toBool() ? QStringLiteral("True") : QStringLiteral("False");
    case QJsonValue::Double: {
        const double d = v.toDouble();
        if (d == std::floor(d) && std::abs(d) < 1e15) return QString::number(qint64(d));
        return QString::number(d, 'g', 17);
    }
    case QJsonValue::Array: return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
    case QJsonValue::Object: return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
    default: return QString();
    }
}

// Python isinstance(v, int) for a JSON value (bool is an int in Python).
bool pyInt(const QJsonValue& v, int* out) {
    if (v.isBool()) {
        *out = v.toBool() ? 1 : 0;
        return true;
    }
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (d != std::floor(d) || std::abs(d) > 2e9) return false;
    *out = int(d);
    return true;
}

Box makeBox(const RectF& r, const QString& cat, const QString& text, const QString& reason) {
    Box b;
    b.x0 = r.x0;
    b.y0 = r.y0;
    b.x1 = r.x1;
    b.y1 = r.y1;
    b.category = cat;
    b.text = text;
    b.source = QStringLiteral("ai");
    b.reason = reason;
    return b;
}

QString cpMid(const QString& s, int cpStart, int cpEnd) {
    const int a = toUtf16Index(s, cpStart), b = toUtf16Index(s, cpEnd);
    return s.mid(a, b - a);
}

}  // namespace

int mapModelAnswer(const QJsonObject& data, const QVector<OcrLine>& lines, int width, int height,
                   QVector<Box>& boxes, const InkRefiner* refiner, bool wrappedValues) {
    auto spanBox = [refiner](const OcrLine& l, int s, int e) {
        return refiner ? refiner->span(l, estimateSpanTight(l, s, e)) : spanToBoxCp(l, s, e);
    };
    // Wrapped values (docs/PLAN.md section 3.23): one box for the first line, one for the rest.
    std::optional<WrapLayout> layout;
    if (wrappedValues) layout.emplace(lines);
    QSet<QString> wrappedSeen;  // a wrapped value found again (repeated value, several findings)
    auto addPieces = [&](const QVector<LinePiece>& pieces, const QString& cat, const QString& reason) {
        if (pieces.size() > 1) {  // single-line spans stay exactly as without wrapped values
            QString key = cat;
            for (const LinePiece& p : pieces) key += QStringLiteral("|%1:%2-%3").arg(p.line).arg(p.start).arg(p.end);
            if (wrappedSeen.contains(key)) return;
            wrappedSeen.insert(key);
        }
        for (const WrappedPart& p : wrappedParts(lines, pieces, refiner)) boxes.append(makeBox(p.rect, cat, p.text, reason));
    };
    auto indexOf = [&lines](const OcrLine* l) { return int(l - lines.constData()); };
    // A span found on one line; with wrapped values it continues on the stacked lines below
    // when it was cut at the wrap edge (the model often copies only the first line's part).
    auto addSpan = [&](const OcrLine& l, int s, int e, const QString& cat, const QString& reason) {
        if (layout) addPieces(extendWrapped(*layout, {LinePiece{indexOf(&l), s, e}}, cat), cat, reason);
        else boxes.append(makeBox(spanBox(l, s, e), cat, cpMid(l.text, s, e), reason));
    };
    QHash<int, const OcrLine*> byId;
    for (const OcrLine& l : lines) byId.insert(l.id, &l);  // later ids win, like a dict
    int aiCount = 0;
    // python uses a set; keep the insertion order here so the output is deterministic
    QVector<QPair<QString, QString>> valuesSeen;

    const QJsonValue findings = data.value(QStringLiteral("findings"));
    for (const QJsonValue& fv : findings.toArray()) {
        if (!fv.isObject()) continue;
        const QJsonObject f = fv.toObject();
        const QString text = pyStrip(f.contains(QStringLiteral("text")) ? pyStr(f.value(QStringLiteral("text"))) : QString());
        const QString cat = normCategory(f.contains(QStringLiteral("category")) ? pyStr(f.value(QStringLiteral("category"))) : QString());
        const QString reason = f.contains(QStringLiteral("reason")) ? pyStr(f.value(QStringLiteral("reason"))) : QString();
        if (text.isEmpty()) continue;
        const OcrLine* line = nullptr;
        int lineId = 0;
        if (pyInt(f.value(QStringLiteral("line_id")), &lineId)) line = byId.value(lineId, nullptr);
        bool hit = false;
        QVector<int> idRange;  // valid line_id..end_line_id range whose text did not match
        if (layout && line) {
            const int li = indexOf(line);
            int endId = 0;
            const OcrLine* endLine = nullptr;
            if (pyInt(f.value(QStringLiteral("end_line_id")), &endId) && endId != lineId)
                endLine = byId.value(endId, nullptr);
            if (endLine) {
                // the ids give the range; the text must confirm it (small models get ids wrong)
                const int ei = indexOf(endLine);
                QVector<int> r = layout->range(li, ei);
                if (r.isEmpty()) r = layout->range(ei, li);  // ids given in reverse order
                if (!r.isEmpty()) {
                    const QVector<LinePiece> pieces = findAcrossLines(lines, r, text);
                    if (!pieces.isEmpty()) {
                        addPieces(pieces, cat, reason);
                        hit = true;
                    } else {
                        idRange = r;
                    }
                }
            }
            if (!hit) {
                // not complete on its line: maybe wrapped over the stacked lines around it
                const TextHit single = findText(toU32(line->text), toU32(text));
                if (!single.whole) {
                    int matched = 0;
                    const QVector<LinePiece> pieces = findAcrossLines(
                        lines, layout->window(li, kMaxWrappedLines, kMaxWrappedLines), text, &matched);
                    if (pieces.size() > 1 && matched > single.matched) {
                        addPieces(pieces, cat, reason);
                        hit = true;
                    }
                }
            }
        }
        if (line && !hit) {
            for (const auto& s : findSpansCp(toU32(line->text), toU32(text))) {
                addSpan(*line, s.first, s.second, cat, reason);
                hit = true;
            }
        }
        const QPair<QString, QString> key{text.toLower(), cat};
        if (!valuesSeen.contains(key)) valuesSeen.append(key);
        if (!hit && layout) {
            // wrong line id: the value may be wrapped somewhere else. Used only when it explains
            // more of the value than the best single line.
            int best = 0;
            QVector<LinePiece> bestPieces;
            for (int s : layout->chainStarts()) {
                int matched = 0;
                const QVector<LinePiece> pieces = findAcrossLines(lines, layout->window(s, 0, int(lines.size())), text, &matched);
                if (pieces.size() > 1 && matched > best) {
                    best = matched;
                    bestPieces = pieces;
                }
            }
            if (!bestPieces.isEmpty()) {
                int bestSingle = 0;
                for (const OcrLine& l : lines) bestSingle = std::max(bestSingle, findText(toU32(l.text), toU32(text)).matched);
                if (best > bestSingle) {
                    addPieces(bestPieces, cat, reason);
                    hit = true;
                }
            }
        }
        if (!hit) {
            // wrong line id or OCR mismatch: search every line
            for (const OcrLine& l : lines) {
                for (const auto& s : findSpansCp(toU32(l.text), toU32(text))) {
                    addSpan(l, s.first, s.second, cat, reason);
                    hit = true;
                }
            }
        }
        if (!hit && line && !idRange.isEmpty()) {
            // the ids gave a valid wrapped range: cover all of it
            QVector<LinePiece> pieces;
            for (int k : idRange) pieces << LinePiece{k, 0, int(toU32(lines[k].text).size())};
            addPieces(pieces, cat, reason + QStringLiteral(" (whole lines: exact text not found)"));
            hit = true;
        }
        if (!hit && line) {
            boxes.append(makeBox(refiner ? refiner->wholeLine(*line) : RectF{line->x0, line->y0, line->x1, line->y1}, cat, line->text,
                                 reason + QStringLiteral(" (whole line: exact text not found)")));
            hit = true;
        }
        aiCount += hit ? 1 : 0;
    }

    // propagate: same value elsewhere in the image (exact match only, >= 4 chars)
    for (const auto& [value, cat] : valuesSeen) {
        const std::u32string v = toU32(value);
        if (v.size() < 4) continue;
        for (const OcrLine& l : lines) {
            const std::u32string low = toU32(l.text.toLower());
            size_t start = 0;
            long long i;
            while ((i = pyFind(low, v, start)) >= 0) {
                const int s = int(i), e = int(i + v.size());
                addSpan(l, s, e, cat, QStringLiteral("repeated value"));
                start = size_t(e);
            }
        }
    }

    const QJsonValue regions = data.value(QStringLiteral("regions"));
    for (const QJsonValue& rv : regions.toArray()) {
        if (!rv.isObject()) continue;
        const QJsonObject r = rv.toObject();
        const QJsonValue bv = r.value(QStringLiteral("box_2d"));
        if (!bv.isArray()) continue;
        const QJsonArray b = bv.toArray();
        if (b.size() != 4) continue;
        bool numeric = true;
        double v[4];
        for (int k = 0; k < 4; ++k) {
            if (b[k].isDouble()) v[k] = b[k].toDouble();
            else if (b[k].isBool()) v[k] = b[k].toBool() ? 1.0 : 0.0;
            else numeric = false;
            if (numeric) v[k] = std::max(0.0, std::min(1000.0, v[k]));
        }
        if (!numeric) continue;
        const double y0 = v[0], x0 = v[1], y1 = v[2], x1 = v[3];
        const RectF region{x0 * width / 1000, y0 * height / 1000, x1 * width / 1000, y1 * height / 1000};
        Box box = makeBox(refiner ? refiner->region(region) : region,
                          normCategory(r.contains(QStringLiteral("category")) ? pyStr(r.value(QStringLiteral("category"))) : QString()),
                          QString(), r.contains(QStringLiteral("reason")) ? pyStr(r.value(QStringLiteral("reason"))) : QString());
        if (box.normalized().area() > 0) {
            boxes.append(box);
            ++aiCount;
        }
    }
    return aiCount;
}

QVector<Box> normalizeBoxes(const QVector<Box>& boxes) {
    QVector<Box> out;
    for (const Box& b : boxes) {
        const Box n = b.normalized();
        if (n.area() > 0) out.append(n);
    }
    return out;
}

QVector<Box> filterByCategories(const QVector<Box>& boxes, const QStringList& enabledCategories) {
    if (enabledCategories.isEmpty()) return boxes;
    // Drop a box only when every one of its categories is a known category the user disabled;
    // unknown categories returned by the model are kept.
    QVector<Box> out;
    for (const Box& b : boxes) {
        bool keep = false;
        for (const QString& c : b.category.split(QLatin1Char('+'))) {
            if (enabledCategories.contains(c) || !sensitiveCategories().contains(c)) {
                keep = true;
                break;
            }
        }
        if (keep) out.append(b);
    }
    return out;
}

// ------------------------------------------------------------------ JSON output

QJsonObject lineToJson(const OcrLine& l) {
    QJsonArray words;
    for (const Word& w : l.words)
        words.append(QJsonObject{{QStringLiteral("text"), w.text}, {QStringLiteral("x0"), w.x0},
                                 {QStringLiteral("y0"), w.y0}, {QStringLiteral("x1"), w.x1},
                                 {QStringLiteral("y1"), w.y1}});
    return QJsonObject{{QStringLiteral("id"), l.id}, {QStringLiteral("text"), l.text},
                       {QStringLiteral("x0"), l.x0}, {QStringLiteral("y0"), l.y0},
                       {QStringLiteral("x1"), l.x1}, {QStringLiteral("y1"), l.y1},
                       {QStringLiteral("words"), words}};
}

QJsonObject boxToJson(const Box& b) {
    return QJsonObject{{QStringLiteral("x0"), b.x0},         {QStringLiteral("y0"), b.y0},
                       {QStringLiteral("x1"), b.x1},         {QStringLiteral("y1"), b.y1},
                       {QStringLiteral("category"), b.category}, {QStringLiteral("text"), b.text},
                       {QStringLiteral("source"), b.source},     {QStringLiteral("reason"), b.reason},
                       {QStringLiteral("enabled"), b.enabled}};
}

}  // namespace aa::detail
