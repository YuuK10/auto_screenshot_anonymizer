// Values wrapped over several OCR lines (DetectOptions::wrappedValues, docs/PLAN.md section
// 3.22): stacked-line structure, continuation of a value cut by a wrap, text search across
// lines, and the two rectangles of a wrapped value. Not in the Python reference.
#include "DetectInternal.h"

#include <algorithm>
#include <cmath>

namespace aa::detail {

namespace {

std::u32string toU32(const QString& s) {
    const QList<uint> v = s.toUcs4();
    return std::u32string(v.begin(), v.end());
}

QString cpMid(const QString& s, int cpStart, int cpEnd) {
    const int a = toUtf16Index(s, cpStart), b = toUtf16Index(s, cpEnd);
    return s.mid(a, b - a);
}

// Simple case mapping, one code point to one code point, so indices stay valid.
std::u32string lowered(const std::u32string& s) {
    std::u32string out(s);
    for (char32_t& c : out) c = QChar::toLower(c);
    return out;
}

std::u32string stripped(const std::u32string& s) {
    size_t b = 0, e = s.size();
    while (b < e && pyIsSpace(s[b])) ++b;
    while (e > b && pyIsSpace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

int nonSpaceCount(const std::u32string& s, size_t from, size_t to) {
    int n = 0;
    for (size_t i = from; i < to && i < s.size(); ++i)
        if (!pyIsSpace(s[i])) ++n;
    return n;
}

// End of the text without trailing spaces.
int trimmedEnd(const std::u32string& s) {
    int e = int(s.size());
    while (e > 0 && pyIsSpace(s[e - 1])) --e;
    return e;
}

double charWidth(const OcrLine& l) {
    const int n = int(l.text.toUcs4().size());
    if (n > 0 && l.x1 > l.x0) return (l.x1 - l.x0) / n;
    return std::max(1.0, (l.y1 - l.y0) * 0.5);
}

double horizontalOverlap(const OcrLine& a, const OcrLine& b) {
    return std::min(a.x1, b.x1) - std::max(a.x0, b.x0);
}

// Characters of tokens, keys, cookies and e-mail addresses that a wrap can cut.
bool isTokenChar(char32_t c) {
    if (QChar::isLetterOrNumber(c)) return true;
    switch (c) {
    case U'-': case U'.': case U'_': case U'~': case U'+': case U'/': case U'=': case U'%':
        return true;
    default:
        return false;
    }
}

// What may follow the tail of a wrapped value on its last line.
bool endsValue(char32_t c) {
    if (pyIsSpace(c)) return true;
    switch (c) {
    case U'"': case U'\'': case U'`': case U',': case U';': case U'&': case U')': case U']': case U'}': case U'>':
        return true;
    default:
        return false;
    }
}

constexpr int kMinCutValueChars = 8;

}  // namespace

bool linesStacked(const OcrLine& above, const OcrLine& below) {
    const double hA = above.y1 - above.y0, hB = below.y1 - below.y0;
    if (hA <= 0 || hB <= 0) return false;
    const double h = std::min(hA, hB);
    if (std::max(hA, hB) > 1.5 * h) return false;          // different text sizes
    if (below.y0 - above.y0 < 0.5 * hA) return false;      // same row, or above
    const double gap = below.y0 - above.y1;
    if (gap > 0.9 * h || gap < -0.4 * h) return false;     // not the next row
    if (horizontalOverlap(above, below) <= 0) return false;
    // A wrap restarts at the left margin or a hanging indent, never far to the right.
    return below.x0 <= above.x0 + 4 * charWidth(above);
}

WrapLayout::WrapLayout(const QVector<OcrLine>& lines)
    : lines_(lines), below_(lines.size(), -1), above_(lines.size(), -1), atEdge_(lines.size(), false) {
    const int n = int(lines.size());
    // nearest stacked row under each line; on a tie, the line starting closest to it
    for (int i = 0; i < n; ++i) {
        int best = -1;
        for (int j = 0; j < n; ++j) {
            if (j == i || !linesStacked(lines[i], lines[j])) continue;
            if (best < 0) {
                best = j;
                continue;
            }
            const double dy = lines[j].y0 - lines[best].y0;
            if (dy < -0.5 || (std::abs(dy) <= 0.5 && std::abs(lines[j].x0 - lines[i].x0) <
                                                         std::abs(lines[best].x0 - lines[i].x0)))
                best = j;
        }
        below_[i] = best;
    }
    // a line continues at most one line: keep the candidate above it that overlaps it most
    for (int j = 0; j < n; ++j) {
        int keep = -1;
        for (int i = 0; i < n; ++i) {
            if (below_[i] != j) continue;
            if (keep < 0 || horizontalOverlap(lines[i], lines[j]) > horizontalOverlap(lines[keep], lines[j])) {
                if (keep >= 0) below_[keep] = -1;
                keep = i;
            } else {
                below_[i] = -1;
            }
        }
        above_[j] = keep;
    }
    // wrap edge = right end of the widest line of each chain (below_ always goes down: no cycle)
    for (int s = 0; s < n; ++s) {
        if (above_[s] >= 0) continue;
        double edge = lines[s].x1;
        for (int k = below_[s]; k >= 0; k = below_[k]) edge = std::max(edge, lines[k].x1);
        for (int k = s; k >= 0; k = below_[k]) atEdge_[k] = lines[k].x1 >= edge - 2 * charWidth(lines[k]);
    }
}

QVector<int> WrapLayout::range(int first, int last) const {
    QVector<int> out{first};
    int cur = first;
    while (cur != last && out.size() < kMaxWrappedLines) {
        cur = below_[cur];
        if (cur < 0) return {};
        out << cur;
    }
    return cur == last ? out : QVector<int>();
}

QVector<int> WrapLayout::window(int i, int before, int after) const {
    QVector<int> up;
    for (int k = above_[i]; k >= 0 && up.size() < before; k = above_[k]) up << k;
    QVector<int> out(up.rbegin(), up.rend());
    out << i;
    int added = 0;
    for (int k = below_[i]; k >= 0 && added < after; k = below_[k], ++added) out << k;
    return out;
}

QVector<int> WrapLayout::chainStarts() const {
    QVector<int> out;
    for (int i = 0; i < below_.size(); ++i)
        if (above_[i] < 0 && below_[i] >= 0) out << i;
    return out;
}

bool wrapsAcrossLines(const QString& category) {
    static const QStringList fixedFormat = {QStringLiteral("phone"), QStringLiteral("ip_address"),
                                            QStringLiteral("national_id"), QStringLiteral("bank_account")};
    return !fixedFormat.contains(category);
}

bool continuesAfterWrap(const QString& category) {
    return category == QLatin1String("auth_token") || category == QLatin1String("cookie") ||
           category == QLatin1String("other");
}

QVector<LinePiece> extendWrapped(const WrapLayout& layout, QVector<LinePiece> pieces, const QString& category) {
    if (pieces.isEmpty() || !continuesAfterWrap(category)) return pieces;
    const bool cookie = category == QLatin1String("cookie");
    const QVector<OcrLine>& lines = layout.lines();
    while (pieces.size() < kMaxWrappedLines) {
        const LinePiece last = pieces.last();
        const std::u32string text = toU32(lines[last.line].text);
        if (last.end - last.start < kMinCutValueChars) break;              // too short to be cut by a wrap
        if (last.end < trimmedEnd(text)) break;                            // value stops inside the line
        if (!layout.atWrapEdge(last.line)) break;                          // line ended early: no wrap
        const int next = layout.below(last.line);
        if (next < 0) break;
        if (!cookie && !isTokenChar(text[last.end - 1])) break;
        const std::u32string nt = toU32(lines[next].text);
        const int ntEnd = trimmedEnd(nt);
        int s = 0;
        while (s < ntEnd && pyIsSpace(nt[s])) ++s;
        int e = s;
        while (e < ntEnd && isTokenChar(nt[e])) ++e;
        if (e == s) break;                           // the next line starts with something else
        if (e < ntEnd && !endsValue(nt[e])) break;   // glued to other text: "Header-Name:", "jdoe@host"
        const int pieceEnd = cookie ? ntEnd : e;
        pieces.append(LinePiece{next, s, pieceEnd});
        if (pieceEnd < ntEnd) break;             // the value ends inside that line
    }
    return pieces;
}

TextHit findText(const std::u32string& hayText, const std::u32string& needleText) {
    const std::u32string hay = lowered(hayText);
    const std::u32string ndl = stripped(lowered(needleText));
    TextHit hit;
    if (ndl.empty()) return hit;
    const size_t i = hay.find(ndl);
    if (i != std::u32string::npos) return TextHit{int(i), int(i + ndl.size()), int(ndl.size()), true};
    // whitespace-insensitive
    std::vector<int> idx;
    std::u32string compactH, compactN;
    for (int k = 0; k < int(hay.size()); ++k)
        if (!pyIsSpace(hay[k])) {
            idx.push_back(k);
            compactH += hay[k];
        }
    for (char32_t c : ndl)
        if (!pyIsSpace(c)) compactN += c;
    if (!compactN.empty()) {
        const size_t j = compactH.find(compactN);
        if (j != std::u32string::npos)
            return TextHit{idx[j], idx[j + compactN.size() - 1] + 1, int(ndl.size()), true};
    }
    // fuzzy: matching blocks covering at least 70 % of the needle
    QVector<MatchBlock> blocks;
    for (const MatchBlock& b : matchingBlocks(hay, ndl))
        if (b.size > 0) blocks << b;
    if (blocks.isEmpty()) return hit;
    int matched = 0;
    for (const MatchBlock& b : blocks) matched += b.size;
    if (double(matched) / double(ndl.size()) < 0.7) return hit;
    const MatchBlock& first = blocks.first();
    const MatchBlock& last = blocks.last();
    hit.start = std::max(0, first.a - first.b);
    hit.end = std::min(int(hay.size()), last.a + (int(ndl.size()) - last.b));
    hit.matched = matched;
    if (hit.end <= hit.start) return TextHit{};
    return hit;
}

QVector<LinePiece> findAcrossLines(const QVector<OcrLine>& lines, const QVector<int>& idx, const QString& text,
                                   int* matched) {
    if (matched) *matched = 0;
    if (idx.isEmpty()) return {};
    std::u32string joined;
    QVector<int> offsets;
    for (int k = 0; k < idx.size(); ++k) {
        if (k > 0) joined += U'\n';
        offsets << int(joined.size());
        joined += toU32(lines[idx[k]].text);
    }
    const std::u32string needle = toU32(text);
    const TextHit hit = findText(joined, needle);
    if (hit.start < 0) return {};
    // a fuzzy span much longer than the value is a scattered match, not the value
    const int valueChars = nonSpaceCount(needle, 0, needle.size());
    if (nonSpaceCount(joined, hit.start, hit.end) > 1.3 * valueChars + 4) return {};
    QVector<LinePiece> pieces;
    for (int k = 0; k < idx.size(); ++k) {
        const int a = offsets[k];
        const int b = a + int(toU32(lines[idx[k]].text).size());
        int s = std::max(hit.start, a), e = std::min(hit.end, b);
        while (s < e && pyIsSpace(joined[s])) ++s;
        while (e > s && pyIsSpace(joined[e - 1])) --e;
        if (e > s) pieces << LinePiece{idx[k], s - a, e - a};
    }
    if (matched && !pieces.isEmpty()) *matched = hit.matched;
    return pieces;
}

QVector<WrappedPart> wrappedParts(const QVector<OcrLine>& lines, const QVector<LinePiece>& pieces,
                                  const InkRefiner* refiner) {
    auto rectOf = [&](const LinePiece& p) {
        const OcrLine& l = lines[p.line];
        return refiner ? refiner->span(l, estimateSpanTight(l, p.start, p.end)) : spanToBoxCp(l, p.start, p.end);
    };
    auto textOf = [&](const LinePiece& p) { return cpMid(lines[p.line].text, p.start, p.end); };
    QVector<WrappedPart> parts;
    if (pieces.isEmpty()) return parts;
    parts << WrappedPart{rectOf(pieces.first()), textOf(pieces.first())};
    if (pieces.size() > 1) {
        WrappedPart rest{rectOf(pieces[1]), QString()};
        for (int k = 1; k < pieces.size(); ++k) {
            const RectF r = rectOf(pieces[k]);
            rest.rect.x0 = std::min(rest.rect.x0, r.x0);
            rest.rect.y0 = std::min(rest.rect.y0, r.y0);
            rest.rect.x1 = std::max(rest.rect.x1, r.x1);
            rest.rect.y1 = std::max(rest.rect.y1, r.y1);
            rest.text += textOf(pieces[k]);
        }
        parts << rest;
    }
    return parts;
}

}  // namespace aa::detail
