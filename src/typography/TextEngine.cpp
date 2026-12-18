#include "TextEngine.h"
#include <QFile>
#include <QStringList>
#include <algorithm>
#include <hb.h>
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>

QString TextEngine::defaultFont() {
    for (const char* p : {"C:/Windows/Fonts/david.ttf", "C:/Windows/Fonts/times.ttf",
                          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
        if (QFile::exists(p)) return p;
    return {};
}

TextEngine::TextEngine(const QString& path, double sizePt) : m_size(sizePt) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray data = m_data = f.readAll();
    hb_blob_t* blob = hb_blob_create(data.constData(), data.size(), HB_MEMORY_MODE_DUPLICATE, nullptr, nullptr);
    hb_face_t* face = hb_face_create(blob, 0);
    m_font = hb_font_create(face);
    hb_font_set_scale(m_font, int(sizePt * 64), int(sizePt * 64));
    hb_face_destroy(face);
    hb_blob_destroy(blob);
}

TextEngine::~TextEngine() { hb_font_destroy(m_font); }

// Shapes [start,end) of a paragraph in visual order; returns the advance width.
static double shapeLine(hb_font_t* font, UBiDi* para, const QString& text, int start, int end,
                        int offset, std::vector<Glyph>& out) {
    while (end > start && text[end - 1].isSpace()) --end;
    if (end == start) return 0;
    UErrorCode err = U_ZERO_ERROR;
    UBiDi* line = ubidi_open();
    ubidi_setLine(para, start, end, line, &err);
    double x = 0;
    const int runs = ubidi_countRuns(line, &err);
    for (int i = 0; U_SUCCESS(err) && i < runs; ++i) {
        int32_t from, len;
        const bool rtl = ubidi_getVisualRun(line, i, &from, &len) == UBIDI_RTL;
        hb_buffer_t* buf = hb_buffer_create();
        hb_buffer_add_utf16(buf, reinterpret_cast<const uint16_t*>(text.utf16()), text.size(), start + from, len);
        hb_buffer_set_direction(buf, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_guess_segment_properties(buf);
        hb_shape(font, buf, nullptr, 0);
        unsigned n;
        const auto* info = hb_buffer_get_glyph_infos(buf, &n);
        const auto* pos = hb_buffer_get_glyph_positions(buf, &n);
        for (unsigned g = 0; g < n; ++g) {
            const double advance = pos[g].x_advance / 64.0;
            out.push_back({info[g].codepoint, x + pos[g].x_offset / 64.0, -pos[g].y_offset / 64.0,
                           offset + int(info[g].cluster), 0, advance, rtl});
            x += advance;
        }
        hb_buffer_destroy(buf);
    }
    ubidi_close(line);
    return x;
}

TextLayout TextEngine::layout(const QString& text, double width, double height, int from, const std::vector<ParaFormat>& formats) const {
    TextLayout result;
    result.end = from;
    if (!m_font || text.isEmpty()) return result;
    int offset = 0, index = -1;
    for (const QString& paragraph : text.split('\n')) {
        ++index;
        if (offset + paragraph.size() < from) { offset += paragraph.size() + 1; continue; }
        const ParaFormat format = index < int(formats.size()) ? formats[index] : ParaFormat{m_size, false};
        hb_font_set_scale(m_font, int(format.size * 64), int(format.size * 64));
        hb_font_extents_t ext;
        hb_font_get_h_extents(m_font, &ext);
        const double ascent = ext.ascender / 64.0, descent = -ext.descender / 64.0;
        const double leading = format.size * 1.3;
        UErrorCode err = U_ZERO_ERROR;
        const auto* chars = reinterpret_cast<const UChar*>(paragraph.utf16());
        UBiDi* bidi = ubidi_open();
        ubidi_setPara(bidi, chars, paragraph.size(), UBIDI_DEFAULT_RTL, nullptr, &err);
        UBreakIterator* breaks = ubrk_open(UBRK_LINE, "he", chars, paragraph.size(), &err);
        const bool rtl = ubidi_getParaLevel(bidi) & 1;
        // 1. Break the rest of the paragraph into lines.
        struct Line { std::vector<Glyph> glyphs; double used; int end; };
        std::vector<Line> lines;
        int start = std::max(0, from - offset);
        do {
            Line line{{}, 0, start};
            for (int next = ubrk_following(breaks, start); next != UBRK_DONE; next = ubrk_next(breaks)) {
                std::vector<Glyph> candidate;
                const double w = shapeLine(m_font, bidi, paragraph, start, next, offset, candidate);
                if (w > width && line.end > start) break;
                line = {std::move(candidate), w, next};
                if (w > width) break;
            }
            start = line.end;
            lines.push_back(std::move(line));
        } while (start < paragraph.size());

        // 2. How many fit, avoiding widows and orphans (never leaving a frame empty).
        const int total = int(lines.size());
        int fit = 0;
        while (fit < total && lines[fit].used <= width
               && result.height + fit * leading + ascent + descent <= height) ++fit;
        if (fit < total) {
            int keep = fit;
            if (total - keep == 1) --keep;
            if (keep == 1 && from <= offset) keep = 0;
            if (keep > 0 || result.lines > 0) fit = std::max(keep, 0);
            result.overflow = true;
        }

        // 3. Place and justify (not the last line of a paragraph).
        for (int i = 0; i < fit; ++i) {
            Line& line = lines[i];
            const int begin = i ? lines[i - 1].end : std::max(0, from - offset);
            const size_t first = result.glyphs.size();
            const auto isSpace = [&](const Glyph& g) { return paragraph[g.cluster - offset] == u' '; };
            const auto spaces = std::count_if(line.glyphs.begin(), line.glyphs.end(), isSpace);
            const bool justify = !format.centered && line.end < paragraph.size() && spaces > 0;
            const double extra = justify ? (width - line.used) / spaces : 0;
            double shift = format.centered ? (width - line.used) / 2 : rtl && !justify ? width - line.used : 0;
            for (Glyph g : line.glyphs) {
                g.x += shift;
                g.y += result.height + ascent;
                g.size = format.size;
                if (isSpace(g)) shift += extra;
                result.glyphs.push_back(g);
            }
            result.spans.push_back({offset + begin, offset + line.end, first, result.glyphs.size(), result.height + ascent, format.size});
            ++result.lines;
            result.height += leading;
            result.end = offset + line.end + (line.end >= paragraph.size() ? 1 : 0);
        }
        ubrk_close(breaks);
        ubidi_close(bidi);
        if (result.overflow) break;
        offset += paragraph.size() + 1;
    }
    return result;
}

int TextEngine::framesNeeded(const QString& text, double width, double height, int from, int cap,
                             const std::vector<ParaFormat>& formats) const {
    int count = 0;
    while (count < cap) {
        const TextLayout r = layout(text, width, height, from, formats);
        if (r.end <= from) break; // no progress: frame too small
        ++count;
        if (!r.overflow) break;
        from = r.end;
    }
    return count;
}

double TextEngine::advance1000(unsigned glyph) const {
    hb_font_set_scale(m_font, 1000, 1000);
    return hb_font_get_glyph_h_advance(m_font, glyph);
}

unsigned TextEngine::glyphFor(char32_t c) const {
    hb_codepoint_t g = 0;
    return hb_font_get_nominal_glyph(m_font, c, &g) ? g : 0;
}

static QPointF pt(float x, float y) { return {x / 64.0, -y / 64.0}; }

QPainterPath TextEngine::outline(unsigned glyph, double size) const {
    hb_font_set_scale(m_font, int(size * 64), int(size * 64));
    static hb_draw_funcs_t* funcs = [] {
        hb_draw_funcs_t* f = hb_draw_funcs_create();
        hb_draw_funcs_set_move_to_func(f, [](hb_draw_funcs_t*, void* p, hb_draw_state_t*, float x, float y, void*) {
            static_cast<QPainterPath*>(p)->moveTo(pt(x, y)); }, nullptr, nullptr);
        hb_draw_funcs_set_line_to_func(f, [](hb_draw_funcs_t*, void* p, hb_draw_state_t*, float x, float y, void*) {
            static_cast<QPainterPath*>(p)->lineTo(pt(x, y)); }, nullptr, nullptr);
        hb_draw_funcs_set_quadratic_to_func(f, [](hb_draw_funcs_t*, void* p, hb_draw_state_t*, float cx, float cy, float x, float y, void*) {
            static_cast<QPainterPath*>(p)->quadTo(pt(cx, cy), pt(x, y)); }, nullptr, nullptr);
        hb_draw_funcs_set_cubic_to_func(f, [](hb_draw_funcs_t*, void* p, hb_draw_state_t*, float ax, float ay, float bx, float by, float x, float y, void*) {
            static_cast<QPainterPath*>(p)->cubicTo(pt(ax, ay), pt(bx, by), pt(x, y)); }, nullptr, nullptr);
        hb_draw_funcs_set_close_path_func(f, [](hb_draw_funcs_t*, void* p, hb_draw_state_t*, void*) {
            static_cast<QPainterPath*>(p)->closeSubpath(); }, nullptr, nullptr);
        return f;
    }();
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    hb_font_draw_glyph(m_font, glyph, funcs, &path);
    return path;
}
