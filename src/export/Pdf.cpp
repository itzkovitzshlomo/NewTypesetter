#include "Pdf.h"
#include "layout/Formats.h"
#include <QSaveFile>
#include <map>
#include <set>

static QByteArray num(double v) { return QByteArray::number(v, 'f', 3); }
static QByteArray hex4(unsigned v) { return QByteArray::number(v, 16).rightJustified(4, '0'); }

static QByteArray stream(const QByteArray& data, const QByteArray& extra = {}) {
    const QByteArray z = qCompress(data).mid(4); // zlib stream without Qt's length prefix
    return "<< /Filter /FlateDecode /Length " + QByteArray::number(z.size()) + extra + " >>\nstream\n" + z + "\nendstream";
}

bool exportPdf(const Document& doc, const TextEngine& engine, const QString& path) {
    const QByteArray& font = engine.fontData();
    if (!engine.valid() || font.startsWith("OTTO")) return false; // TrueType outlines only

    // Objects 1..5 are fixed: catalog, page tree, font, CID font, descriptor; 6 the font file, 7 the ToUnicode map.
    std::vector<QByteArray> objects(7);
    std::set<unsigned> used;
    std::map<unsigned, QString> unicode; // glyph -> text, for copy and search
    const auto learn = [&](char32_t c, const QString& as) {
        if (const unsigned g = engine.glyphFor(c)) unicode.try_emplace(g, as);
    };
    for (const auto& s : doc.stories)
        for (char32_t c : s.text.toStdU32String()) learn(c, QString::fromUcs4(&c, 1));
    // The shaper may merge letter and point into one Hebrew presentation form.
    for (char32_t c = 0xFB1D; c <= 0xFB4F; ++c)
        learn(c, QString(QChar(char16_t(c))).normalized(QString::NormalizationForm_D));
    // Page numbers are substituted into master text, so every digit needs a Unicode mapping.
    for (char32_t c = U'0'; c <= U'9'; ++c) learn(c, QString(QChar(char16_t(c))));
    QByteArray kids;
    int mainFrom = 0;
    for (size_t pi = 0; pi < doc.pages.size(); ++pi) {
        const Page& page = doc.pages[pi];
        std::vector<Frame> frames = doc.masterFrames(pi);
        frames.insert(frames.end(), page.frames.begin(), page.frames.end());
        QByteArray content;
        for (const Frame& frame : frames) {
            const Story* story = nullptr;
            for (const auto& s : doc.stories)
                if (s.id == frame.storyId) story = &s;
            if (!story) continue;
            const bool main = story->id == Document::MainStory;
            QString body = story->text;
            if (doc.isMasterStory(story->id)) body = doc.substituted(body, pi);
            const TextLayout t = engine.layout(body, frame.w, frame.h, main ? mainFrom : 0, paraFormats(doc, *story));
            if (main) mainFrom = t.end;
            for (const LineSpan& line : t.spans) {
                content += "BT\n"; // glyphs go left to right; readers restore logical order
                for (size_t i = line.first; i < line.last; ++i) {
                    const Glyph& g = t.glyphs[i];
                    used.insert(g.id);
                    content += "/F1 " + num(g.size) + " Tf 1 0 0 1 " + num(frame.x + g.x) + ' '
                             + num(doc.settings.pageHeightPt - frame.y - g.y) + " Tm <" + hex4(g.id) + "> Tj\n";
                }
                content += "ET\n";
            }
        }
        const int id = int(objects.size()) + 1;
        objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + num(doc.settings.pageWidthPt) + ' '
            + num(doc.settings.pageHeightPt) + "] /Resources << /Font << /F1 3 0 R >> >> /Contents "
            + QByteArray::number(id + 1) + " 0 R >>");
        objects.push_back(stream(content));
        kids += QByteArray::number(id) + " 0 R ";
    }

    QByteArray widths;
    for (unsigned g : used) widths += QByteArray::number(g) + " [" + num(engine.advance1000(g)) + "] ";
    objects[0] = "<< /Type /Catalog /Pages 2 0 R /Lang (he) >>";
    objects[1] = "<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(int(doc.pages.size())) + " >>";
    objects[2] = "<< /Type /Font /Subtype /Type0 /BaseFont /Embedded /Encoding /Identity-H /DescendantFonts [4 0 R] /ToUnicode 7 0 R >>";
    objects[3] = "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /Embedded /CIDSystemInfo << /Registry (Adobe) "
                 "/Ordering (Identity) /Supplement 0 >> /FontDescriptor 5 0 R /CIDToGIDMap /Identity /W [" + widths + "] >>";
    objects[4] = "<< /Type /FontDescriptor /FontName /Embedded /Flags 4 /FontBBox [-500 -300 1500 1000] "
                 "/ItalicAngle 0 /Ascent 900 /Descent -250 /CapHeight 700 /StemV 80 /FontFile2 6 0 R >>";
    objects[5] = stream(font, " /Length1 " + QByteArray::number(font.size()));

    QByteArray cmap = "/CIDInit /ProcSet findresource begin 12 dict begin begincmap\n"
        "/CMapName /ToUni def /CMapType 2 def 1 begincodespacerange <0000> <FFFF> endcodespacerange\n";
    for (const auto& [g, text] : unicode) {
        if (!used.count(g)) continue;
        cmap += "1 beginbfchar <" + hex4(g) + "> <";
        for (QChar c : text) cmap += hex4(c.unicode());
        cmap += "> endbfchar\n";
    }
    objects[6] = stream(cmap + "endcmap CMapName currentdict /CMap defineresource pop end end");

    QByteArray out = "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n", xref;
    for (size_t i = 0; i < objects.size(); ++i) {
        xref += QByteArray::number(out.size()).rightJustified(10, '0') + " 00000 n \n";
        out += QByteArray::number(int(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const QByteArray count = QByteArray::number(int(objects.size() + 1));
    const QByteArray start = QByteArray::number(out.size());
    out += "xref\n0 " + count + "\n0000000000 65535 f \n" + xref
         + "trailer\n<< /Size " + count + " /Root 1 0 R >>\nstartxref\n" + start + "\n%%EOF\n";

    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(out) == out.size() && file.commit();
}
