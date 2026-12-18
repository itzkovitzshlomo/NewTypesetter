#include "Docx.h"
#include <QFile>
#include <QHash>
#include <QSet>
#include <QXmlStreamReader>
#include <QtEndian>
#include <zlib.h>

// Returns one entry of a zip archive (stored or deflated), empty on any problem.
static QByteArray zipEntry(const QByteArray& zip, const QByteArray& name) {
    const auto u16 = [&](qsizetype o) { return o >= 0 && o + 2 <= zip.size() ? qFromLittleEndian<quint16>(zip.constData() + o) : 0; };
    const auto u32 = [&](qsizetype o) { return o >= 0 && o + 4 <= zip.size() ? qFromLittleEndian<quint32>(zip.constData() + o) : 0u; };
    const qsizetype end = zip.lastIndexOf("PK\x05\x06");
    if (end < 0) return {};
    qsizetype p = u32(end + 16);
    for (int i = 0; i < u16(end + 10); ++i, p += 46 + u16(p + 28) + u16(p + 30) + u16(p + 32)) {
        if (zip.mid(p + 46, u16(p + 28)) != name) continue;
        const quint32 packed = u32(p + 20), size = u32(p + 24);
        const qsizetype local = u32(p + 42), data = local + 30 + u16(local + 26) + u16(local + 28);
        if (data + packed > zip.size() || size > 100'000'000) return {};
        if (u16(p + 10) == 0) return zip.mid(data, packed);
        QByteArray out(size, 0);
        z_stream z{};
        if (u16(p + 10) != 8 || inflateInit2(&z, -MAX_WBITS) != Z_OK) return {};
        z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(zip.constData() + data));
        z.avail_in = packed;
        z.next_out = reinterpret_cast<Bytef*>(out.data());
        z.avail_out = size;
        const int r = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        return r == Z_STREAM_END ? out : QByteArray();
    }
    return {};
}

std::optional<DocxContent> readDocx(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const QByteArray zip = file.readAll();
    const QByteArray body = zipEntry(zip, "word/document.xml");
    if (body.isEmpty()) return std::nullopt;

    QHash<QString, int> levels; // style id -> our style
    QString id;
    for (QXmlStreamReader x(zipEntry(zip, "word/styles.xml")); !x.atEnd();) {
        if (x.readNext() != QXmlStreamReader::StartElement) continue;
        if (x.name() == u"style") id = x.attributes().value("w:styleId").toString();
        if (x.name() == u"name") {
            const QString n = x.attributes().value("w:val").toString().toLower();
            if (n == "title" || n == "heading 1") levels[id] = 1;
            else if (n.startsWith("heading")) levels[id] = 2;
        }
    }

    DocxContent out;
    QSet<QString> warnings;
    QString paragraph;
    int style = 0;
    bool inRun = false, first = true;
    QXmlStreamReader x(body);
    while (!x.atEnd()) {
        const auto token = x.readNext();
        const auto n = x.name();
        if (token == QXmlStreamReader::StartElement) {
            if (n == u"Fallback") x.skipCurrentElement();
            else if (n == u"txbxContent") { warnings.insert(QStringLiteral("תיבות טקסט")); x.skipCurrentElement(); }
            else if (n == u"p") { paragraph.clear(); style = 0; }
            else if (n == u"pStyle") style = levels.value(x.attributes().value("w:val").toString());
            else if (n == u"r") inRun = true;
            else if (n == u"t") paragraph += x.readElementText();
            else if (inRun && (n == u"tab" || n == u"br")) { paragraph += ' '; warnings.insert(QStringLiteral("טאבים ומעברי שורה (הומרו לרווח)")); }
            else if (n == u"footnoteReference" || n == u"endnoteReference") warnings.insert(QStringLiteral("הערות שוליים וסיום"));
            else if (n == u"tbl") warnings.insert(QStringLiteral("מבנה טבלאות (הטקסט יובא כפסקאות)"));
            else if (n == u"drawing" || n == u"pict") warnings.insert(QStringLiteral("תמונות וציורים"));
        } else if (token == QXmlStreamReader::EndElement) {
            if (n == u"r") inRun = false;
            else if (n == u"p") {
                if (!first) out.text += '\n';
                first = false;
                out.text += paragraph;
                out.styles.push_back(style);
            }
        }
    }
    if (x.hasError()) return std::nullopt;
    out.warnings = warnings.values();
    out.warnings << QStringLiteral("עיצוב תווים (הדגשה, גופן, צבע)");
    return out;
}
