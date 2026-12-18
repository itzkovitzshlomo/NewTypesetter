#pragma once
#include <QPainterPath>
#include <QString>
#include <vector>

struct hb_font_t;

struct Glyph { unsigned id; double x, y; int cluster; double size = 0; double advance = 0; bool rtl = false; }; // cluster: logical index in the text
struct ParaFormat { double size; bool centered; };
struct LineSpan { int begin, end; size_t first, last; double baseline = 0, size = 0; }; // text range, glyph range, baseline
struct TextLayout { std::vector<LineSpan> spans; std::vector<Glyph> glyphs; int lines = 0; bool overflow = false; int end = 0; double height = 0; }; // end: first index that did not fit

// Adapter: the only place that knows HarfBuzz and ICU.
class TextEngine {
public:
    TextEngine(const QString& fontPath, double sizePt);
    ~TextEngine();
    TextEngine(const TextEngine&) = delete;
    static QString defaultFont();
    const QByteArray& fontData() const { return m_data; }
    unsigned glyphFor(char32_t c) const; // 0 if the font has none
    double advance1000(unsigned glyph) const;
    bool valid() const { return m_font; }
    TextLayout layout(const QString& text, double width, double height, int from = 0, const std::vector<ParaFormat>& formats = {}) const;
    // Extra frames of this size needed for the text from "from" to fit (capped).
    int framesNeeded(const QString& text, double width, double height, int from, int cap = 1000, const std::vector<ParaFormat>& formats = {}) const;
    QPainterPath outline(unsigned glyph, double size) const;
private:
    hb_font_t* m_font = nullptr;
    double m_size;
    QByteArray m_data;
};
