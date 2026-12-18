#include "TextNavigation.h"
#include <QChar>
#include <QTextBoundaryFinder>
#include <algorithm>
#include <cmath>
#include <limits>

namespace text {
namespace {
int clampIndex(const QString& s, int i) { return std::clamp(i, 0, int(s.size())); }
}

int nextGrapheme(const QString& s, int i) {
    i = clampIndex(s, i);
    if (i >= int(s.size())) return int(s.size());
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, s);
    f.setPosition(i);
    const int n = f.toNextBoundary();
    return n < 0 ? int(s.size()) : n;
}

int prevGrapheme(const QString& s, int i) {
    i = clampIndex(s, i);
    if (i <= 0) return 0;
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, s);
    f.setPosition(i);
    const int p = f.toPreviousBoundary();
    return p < 0 ? 0 : p;
}

Range wordAt(const QString& s, int i) {
    if (s.isEmpty()) return {};
    i = clampIndex(s, i);
    QTextBoundaryFinder f(QTextBoundaryFinder::Word, s);
    f.setPosition(i);
    int begin = f.toPreviousBoundary();
    if (begin < 0) begin = 0;
    f.setPosition(i);
    int end = f.toNextBoundary();
    if (end < 0) end = int(s.size());
    return {begin, end};
}

Range paragraphAt(const QString& s, int i) {
    i = clampIndex(s, i);
    const int begin = i > 0 ? s.lastIndexOf(QChar('\n'), i - 1) + 1 : 0;
    const int nl = s.indexOf(QChar('\n'), i);
    return {begin, nl < 0 ? int(s.size()) : nl};
}

bool rtlAt(const QString& s, int i) {
    for (int k = paragraphAt(s, i).begin; k < s.size(); ++k) {
        const QChar c = s.at(k);
        if (c == QChar('\n')) break;
        const QChar::Direction d = c.direction();
        if (d == QChar::DirL) return false;
        if (d == QChar::DirR || d == QChar::DirAL) return true;
    }
    return false;
}

Range lineAt(const TextLayout& layout, int i, const QString& s) {
    for (const LineSpan& sp : layout.spans)
        if (sp.begin <= i && i < sp.end) return {sp.begin, sp.end};
    for (const LineSpan& sp : layout.spans)
        if (sp.end == i) return {sp.begin, sp.end};
    return paragraphAt(s, i);
}

std::optional<Caret> caretFor(const TextLayout& layout, int index) {
    const auto& spans = layout.spans;
    // Pass 0: the line that holds the character. Pass 1: the end of the text.
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t k = 0; k < spans.size(); ++k) {
            const LineSpan& sp = spans[k];
            const bool inside = pass == 0
                ? (sp.begin <= index && index < sp.end)
                : (index == sp.end && (k + 1 == spans.size() || spans[k + 1].begin != index));
            if (!inside) continue;

            bool found = false;
            double left = 0, right = 0;
            bool rtl = false;
            for (size_t g = sp.first; g < sp.last; ++g) {
                const Glyph& gl = layout.glyphs[g];
                if (gl.cluster != index) continue;
                if (!found) {
                    left = gl.x;
                    right = gl.x + gl.advance;
                    rtl = gl.rtl;
                    found = true;
                } else {
                    left = std::min(left, gl.x);
                    right = std::max(right, gl.x + gl.advance);
                }
            }
            if (found) return Caret{rtl ? right : left, sp.baseline, sp.size};
            // At the logical end of a line, use the trailing edge of the
            // glyph cluster with the greatest logical UTF-16 index. In a pure
            // RTL run this is the left edge of the first visual glyph, not the
            // right edge of the last visual glyph.
            if (index == sp.end && sp.last > sp.first) {
                int lastCluster = std::numeric_limits<int>::min();
                double left = std::numeric_limits<double>::max();
                double right = std::numeric_limits<double>::lowest();
                bool rtl = false;
                for (size_t g = sp.first; g < sp.last; ++g) {
                    const Glyph& gl = layout.glyphs[g];
                    if (gl.cluster > lastCluster) {
                        lastCluster = gl.cluster;
                        left = gl.x;
                        right = gl.x + gl.advance;
                        rtl = gl.rtl;
                    } else if (gl.cluster == lastCluster) {
                        left = std::min(left, gl.x);
                        right = std::max(right, gl.x + gl.advance);
                    }
                }
                return Caret{rtl ? left : right, sp.baseline, sp.size};
            }
            // A trimmed space or an empty line: use the visual trailing edge.
            if (sp.last > sp.first) {
                const Glyph& first = layout.glyphs[sp.first];
                const Glyph& last = layout.glyphs[sp.last - 1];
                return Caret{first.rtl ? first.x : last.x + last.advance, sp.baseline, sp.size};
            }
            return Caret{0, sp.baseline, sp.size};
        }
    }
    return std::nullopt;
}

std::optional<int> hitTest(const QString& s, const TextLayout& layout, QPointF p) {
    if (layout.spans.empty()) return std::nullopt;
    // Nearest line by its middle, then nearest edge of its glyphs.
    size_t best = 0;
    double bestLine = std::numeric_limits<double>::max();
    for (size_t k = 0; k < layout.spans.size(); ++k) {
        const LineSpan& sp = layout.spans[k];
        const double d = std::abs(p.y() - (sp.baseline - sp.size * 0.35));
        if (d < bestLine) { bestLine = d; best = k; }
    }
    const LineSpan& sp = layout.spans[best];
    if (sp.last == sp.first) return sp.begin;

    int result = sp.begin;
    double bestX = std::numeric_limits<double>::max();
    for (size_t g = sp.first; g < sp.last; ++g) {
        const Glyph& gl = layout.glyphs[g];
        const double left = gl.x, right = gl.x + gl.advance;
        // Logical "before" sits on the right edge of an RTL glyph, the left edge of an LTR one.
        const double before = gl.rtl ? right : left;
        const double after = gl.rtl ? left : right;
        if (std::abs(p.x() - before) < bestX) { bestX = std::abs(p.x() - before); result = gl.cluster; }
        if (std::abs(p.x() - after) < bestX) { bestX = std::abs(p.x() - after); result = nextGrapheme(s, gl.cluster); }
    }
    return result;
}

} // namespace text
