#include "Document.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>

#define FIELDS(X) X(pageWidthPt) X(pageHeightPt) X(marginTopPt) X(marginBottomPt) \
    X(marginInsidePt) X(marginOutsidePt) X(bleedTopPt) X(bleedBottomPt) \
    X(bleedInsidePt) X(bleedOutsidePt) X(columnGapPt)

namespace {
QJsonArray framesJson(const std::vector<Frame>& frames) {
    QJsonArray out;
    for (const auto& f : frames)
        out.append(QJsonObject{{"id", f.id}, {"layer", f.layerId}, {"x", f.x}, {"y", f.y},
                               {"w", f.w}, {"h", f.h}, {"story", f.storyId}});
    return out;
}
std::vector<Frame> framesFromJson(const QJsonArray& arr) {
    std::vector<Frame> out;
    for (const auto& fv : arr) {
        const QJsonObject f = fv.toObject();
        out.push_back({f["id"].toString(), f["layer"].toString(), f["x"].toDouble(), f["y"].toDouble(),
                       f["w"].toDouble(), f["h"].toDouble(), f["story"].toString()});
    }
    return out;
}
} // namespace

QString Document::newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

Document Document::create() {
    Document d;
    d.id = newId();
    d.layers = {{newId(), QStringLiteral("שכבה 1")}};
    d.pages = {{newId(), {}, {}}};
    return d;
}

Story* Document::story(const QString& storyId) {
    for (auto& s : stories)
        if (s.id == storyId) return &s;
    return nullptr;
}

const Story* Document::story(const QString& storyId) const {
    for (const auto& s : stories)
        if (s.id == storyId) return &s;
    return nullptr;
}

MasterPage* Document::master(const QString& id) {
    for (auto& m : masters)
        if (m.id == id) return &m;
    return nullptr;
}

const MasterPage* Document::master(const QString& id) const {
    for (const auto& m : masters)
        if (m.id == id) return &m;
    return nullptr;
}

QString Document::masterIdFor(size_t page) const {
    if (page >= pages.size()) return {};
    if (!pages[page].masterId.isEmpty()) return pages[page].masterId;
    if (!settings.facingPages) return rightMasterId;
    return page % 2 == 0 ? rightMasterId : leftMasterId; // same side rule as mainFrames
}

std::vector<Frame> Document::masterFrames(size_t page) const {
    const MasterPage* m = master(masterIdFor(page));
    return m ? m->frames : std::vector<Frame>{};
}

bool Document::isMasterStory(const QString& storyId) const {
    for (const auto& m : masters)
        for (const auto& f : m.frames)
            if (f.storyId == storyId) return true;
    return false;
}

QString Document::substituted(const QString& text, size_t page) const {
    QString out = text;
    out.replace(QChar(PageNumberVariable), QString::number(pageNumber(page)));
    return out;
}

std::vector<Spread> Document::spreads() const {
    std::vector<Spread> out;
    for (size_t i = 0; i < pages.size(); ++i) {
        const bool join = settings.facingPages && !out.empty() && out.back().size() == 1
                          && (settings.firstPageRight || i > 1);
        if (join) out.back().push_back(pages[i].id);
        else out.push_back({pages[i].id});
    }
    return out;
}

QByteArray Document::toJson() const {
    QJsonObject s;
#define SAVE(f) s[#f] = settings.f;
    FIELDS(SAVE)
    s["columnCount"] = settings.columnCount;
    s["facingPages"] = settings.facingPages;
    s["firstPageRight"] = settings.firstPageRight;
    QJsonArray ls, ps, ms, ts, sizes;
    for (const auto& l : layers)
        ls.append(QJsonObject{{"id", l.id}, {"name", l.name}, {"visible", l.visible}, {"locked", l.locked}});
    for (const auto& p : pages)
        ps.append(QJsonObject{{"id", p.id}, {"frames", framesJson(p.frames)}, {"master", p.masterId}});
    for (const auto& m : masters)
        ms.append(QJsonObject{{"id", m.id}, {"name", m.name}, {"frames", framesJson(m.frames)}});
    for (const auto& t : stories) {
        QJsonArray a;
        for (int i : t.styles) a.append(i);
        ts.append(QJsonObject{{"id", t.id}, {"text", t.text}, {"styles", a}});
    }
    for (const auto& st : styles) sizes.append(st.sizePt);
    return QJsonDocument(QJsonObject{{"stories", ts}, {"styleSizes", sizes}, {"version", 1}, {"id", id},
                                     {"settings", s}, {"layers", ls}, {"pages", ps}, {"masters", ms},
                                     {"rightMaster", rightMasterId}, {"leftMaster", leftMasterId},
                                     {"firstPageNumber", firstPageNumber}}).toJson();
}

std::optional<Document> Document::fromJson(const QByteArray& data) {
    const QJsonObject o = QJsonDocument::fromJson(data).object();
    if (o["version"].toInt() != 1 || o["pages"].toArray().isEmpty()) return std::nullopt;
    Document d;
    d.id = o["id"].toString();
    const QJsonObject s = o["settings"].toObject();
#define LOAD(f) d.settings.f = s[#f].toDouble(d.settings.f);
    FIELDS(LOAD)
    d.settings.columnCount = s["columnCount"].toInt(1);
    d.settings.facingPages = s["facingPages"].toBool(true);
    d.settings.firstPageRight = s["firstPageRight"].toBool();
    for (const auto& v : o["layers"].toArray()) {
        const auto l = v.toObject();
        d.layers.push_back({l["id"].toString(), l["name"].toString(), l["visible"].toBool(true), l["locked"].toBool()});
    }
    for (const auto& v : o["pages"].toArray()) {
        const QJsonObject p = v.toObject();
        d.pages.push_back({p["id"].toString(), framesFromJson(p["frames"].toArray()), p["master"].toString()});
    }
    // Files written before masters existed have none of these keys; the defaults cover that.
    for (const auto& v : o["masters"].toArray()) {
        const QJsonObject m = v.toObject();
        d.masters.push_back({m["id"].toString(), m["name"].toString(), framesFromJson(m["frames"].toArray())});
    }
    d.rightMasterId = o["rightMaster"].toString();
    d.leftMasterId = o["leftMaster"].toString();
    d.firstPageNumber = o["firstPageNumber"].toInt(1);
    for (const auto& v : o["stories"].toArray()) {
        Story t{v.toObject()["id"].toString(), v.toObject()["text"].toString()};
        for (const auto& i : v.toObject()["styles"].toArray()) t.styles.push_back(i.toInt());
        d.stories.push_back(std::move(t));
    }
    const auto sizes = o["styleSizes"].toArray();
    for (int i = 0; i < int(d.styles.size()) && i < sizes.size(); ++i)
        d.styles[i].sizePt = sizes[i].toDouble(d.styles[i].sizePt);
    return d;
}

EditText::EditText(QString s, qsizetype p, QString r, QString i)
    : storyId(std::move(s)), removed(std::move(r)), inserted(std::move(i)), pos(p) {}

void EditText::execute(Document& d) {
    if (!d.story(storyId)) d.stories.push_back({storyId, {}, {}});
    Story* s = d.story(storyId);
    const QChar nl = QLatin1Char('\n');
    touchesStyles = removed.contains(nl) || inserted.contains(nl);
    if (!touchesStyles) {
        s->text.replace(pos, removed.size(), inserted);
        return;
    }
    const size_t at = size_t(s->text.left(pos).count(nl)); // paragraph index at pos
    const size_t breaksOut = size_t(removed.count(nl)), breaksIn = size_t(inserted.count(nl));
    stylesBefore = s->styles;
    std::vector<int> st = s->styles;
    const size_t paragraphs = size_t(s->text.count(nl)) + 1;
    if (st.size() < paragraphs) st.resize(paragraphs, 0);
    const int style = st[at];
    st.erase(st.begin() + std::ptrdiff_t(at + 1),
             st.begin() + std::ptrdiff_t(std::min(st.size(), at + 1 + breaksOut)));
    st.insert(st.begin() + std::ptrdiff_t(at + 1), breaksIn, style);
    s->text.replace(pos, removed.size(), inserted);
    s->styles = std::move(st);
}

void EditText::undo(Document& d) {
    Story* s = d.story(storyId);
    if (!s) return;
    s->text.replace(pos, inserted.size(), removed);
    if (touchesStyles) s->styles = stylesBefore;
}

bool EditText::canAppend(const EditText& next) const {
    if (touchesStyles || next.touchesStyles || !removed.isEmpty() || !next.removed.isEmpty()) return false;
    if (storyId != next.storyId || next.inserted.isEmpty() || next.pos != pos + qsizetype(inserted.size()))
        return false;
    return std::none_of(next.inserted.begin(), next.inserted.end(), [](QChar c) { return c.isSpace(); });
}

void History::run(Document& d, std::unique_ptr<Command> c) {
    auto* typed = dynamic_cast<EditText*>(c.get());
    c->execute(d);
    m_undone.clear();
    const bool burst = m_timer.isValid() && m_timer.elapsed() < 1500;
    m_timer.start();
    if (typed && burst && !m_done.empty()) {
        auto* prev = dynamic_cast<EditText*>(m_done.back().get());
        if (prev && prev->canAppend(*typed)) {
            prev->inserted += typed->inserted;
            return;
        }
    }
    m_done.push_back(std::move(c));
}
void History::undo(Document& d) {
    if (m_done.empty()) return;
    m_done.back()->undo(d);
    m_undone.push_back(std::move(m_done.back()));
    m_done.pop_back();
}
void History::redo(Document& d) {
    if (m_undone.empty()) return;
    m_undone.back()->execute(d);
    m_done.push_back(std::move(m_undone.back()));
    m_undone.pop_back();
}
