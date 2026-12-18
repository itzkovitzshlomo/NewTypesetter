#pragma once
#include <QByteArray>
#include <QElapsedTimer>
#include <QString>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

struct DocumentSettings {
    double pageWidthPt = 467.72, pageHeightPt = 666.14; // 165 x 235 mm
    double marginTopPt = 70.87, marginBottomPt = 56.69, marginInsidePt = 56.69, marginOutsidePt = 56.69;
    double bleedTopPt = 0, bleedBottomPt = 0, bleedInsidePt = 0, bleedOutsidePt = 0;
    int columnCount = 1;
    double columnGapPt = 14.17;
    bool facingPages = true, firstPageRight = false;
};
struct Layer { QString id, name; bool visible = true, locked = false; };
struct Frame { QString id, layerId; double x = 0, y = 0, w = 0, h = 0; QString storyId{}; };
// Text is stored in logical order; "\n" ends a paragraph.
struct Story { QString id, text; std::vector<int> styles{}; }; // styles: index per paragraph
struct ParagraphStyle { QString name; double sizePt; bool centered; };
// An empty masterId means the page uses the default master for its side.
struct Page { QString id; std::vector<Frame> frames; QString masterId{}; };
// Frames of a master are drawn on every page that uses it; pages hold no copies.
struct MasterPage { QString id, name; std::vector<Frame> frames; };
using Spread = std::vector<QString>;

// Placeholder for the page number inside master text, replaced when a page is drawn.
inline constexpr char16_t PageNumberVariable = u'\uE000';

struct Document {
    QString id;
    DocumentSettings settings;
    std::vector<Layer> layers;
    std::vector<Page> pages;
    std::vector<MasterPage> masters;
    QString rightMasterId, leftMasterId; // defaults, used by pages that name no master
    int firstPageNumber = 1;
    std::vector<Story> stories;
    std::vector<ParagraphStyle> styles{{QStringLiteral("טקסט רץ"), 12, false},
        {QStringLiteral("נושא ראשי"), 18, true}, {QStringLiteral("כותרת קטנה"), 14, true}};

    Story* story(const QString& storyId);
    const Story* story(const QString& storyId) const;
    MasterPage* master(const QString& id);
    const MasterPage* master(const QString& id) const;
    // Master a page uses: its own choice, else the default for its side.
    QString masterIdFor(size_t page) const;
    std::vector<Frame> masterFrames(size_t page) const;
    bool isMasterStory(const QString& storyId) const;
    QString substituted(const QString& text, size_t page) const;
    int pageNumber(size_t page) const { return firstPageNumber + int(page); }

    static inline const QString MainStory = QStringLiteral("main");
    // One frame per column, rightmost first. Right-bound book: even index has the inside margin on the right.
    std::vector<Frame> mainFrames(size_t page) const {
        const auto& s = settings;
        const double left = s.facingPages && page % 2 ? s.marginInsidePt : s.marginOutsidePt;
        const double total = s.pageWidthPt - s.marginInsidePt - s.marginOutsidePt;
        const double w = (total - (s.columnCount - 1) * s.columnGapPt) / s.columnCount;
        std::vector<Frame> out;
        for (int i = 0; i < s.columnCount; ++i)
            out.push_back({newId(), layers.empty() ? QString() : layers[0].id,
                           left + total - w - i * (w + s.columnGapPt), s.marginTopPt, w,
                           s.pageHeightPt - s.marginTopPt - s.marginBottomPt, MainStory});
        return out;
    }
    static bool hasMain(const Page& p) {
        for (const auto& f : p.frames)
            if (f.storyId == MainStory) return true;
        return false;
    }

    static QString newId();
    static Document create();
    std::vector<Spread> spreads() const;
    QByteArray toJson() const;
    static std::optional<Document> fromJson(const QByteArray& data);
};

struct Command {
    virtual ~Command() = default;
    virtual void execute(Document&) = 0;
    virtual void undo(Document&) = 0;
};
struct AddPage : Command {
    Page page{Document::newId(), {}, {}};
    void execute(Document& d) override {
        if (page.frames.empty())
            for (const auto& p : d.pages)
                if (Document::hasMain(p)) { page.frames = d.mainFrames(d.pages.size()); break; }
        d.pages.push_back(page);
    }
    void undo(Document& d) override { d.pages.pop_back(); }
};
// Add, change or remove one frame: an empty "before" adds, an empty "after" removes.
struct EditFrame : Command {
    size_t page;
    std::optional<Frame> before, after;
    EditFrame(size_t p, std::optional<Frame> b, std::optional<Frame> a) : page(p), before(b), after(a) {}
    void execute(Document& d) override { apply(d, before, after); }
    void undo(Document& d) override { apply(d, after, before); }
private:
    void apply(Document& d, const std::optional<Frame>& from, const std::optional<Frame>& to) {
        auto& v = d.pages[page].frames;
        size_t i = 0;
        while (from && i < v.size() && v[i].id != from->id) ++i;
        if (!from) { if (to) v.push_back(*to); }
        else if (i == v.size()) return;
        else if (to) v[i] = *to;
        else v.erase(v.begin() + i);
    }
};
// Replaces "removed" at pos with "inserted". pos counts UTF-16 units. Paragraph styles follow
// line breaks: a new break copies the style of its paragraph, a removed break drops one entry.
struct EditText : Command {
    QString storyId, removed, inserted;
    qsizetype pos;
    EditText(QString s, qsizetype p, QString r, QString i);
    void execute(Document& d) override;
    void undo(Document& d) override;
    // Consecutive typing inside one word becomes one undo step.
    bool canAppend(const EditText& next) const;
private:
    bool touchesStyles = false;
    std::vector<int> stylesBefore;
};
// Adds the main text frame to every page that lacks one.
struct AddMainFrames : Command {
    std::vector<std::pair<size_t, QString>> added;
    void execute(Document& d) override {
        added.clear();
        for (size_t i = 0; i < d.pages.size(); ++i)
            if (!Document::hasMain(d.pages[i])) {
                for (const Frame& f : d.mainFrames(i)) {
                    d.pages[i].frames.push_back(f);
                    added.push_back({i, f.id});
                }
            }
    }
    void undo(Document& d) override {
        for (const auto& [page, id] : added)
            std::erase_if(d.pages[page].frames, [&](const Frame& f) { return f.id == id; });
    }
};
// Several commands that undo as one step.
struct Batch : Command {
    std::vector<std::unique_ptr<Command>> items;
    void execute(Document& d) override { for (auto& c : items) c->execute(d); }
    void undo(Document& d) override { for (auto it = items.rbegin(); it != items.rend(); ++it) (*it)->undo(d); }
};
// New page settings; main text frames follow the margins.
struct SetSettings : Command {
    DocumentSettings before, after;
    std::vector<Page> pages;
    SetSettings(DocumentSettings b, DocumentSettings a) : before(b), after(a) {}
    void execute(Document& d) override {
        pages = d.pages;
        d.settings = after;
        for (size_t i = 0; i < d.pages.size(); ++i) {
            if (!Document::hasMain(d.pages[i])) continue;
            auto& v = d.pages[i].frames;
            std::erase_if(v, [](const Frame& f) { return f.storyId == Document::MainStory; });
            for (const Frame& f : d.mainFrames(i)) v.push_back(f);
        }
    }
    void undo(Document& d) override { d.settings = before; d.pages = pages; }
};
struct SetStory : Command {
    Story before, after;
    SetStory(Story b, Story a) : before(b), after(a) {}
    void execute(Document& d) override { apply(d, after); }
    void undo(Document& d) override { apply(d, before); }
private:
    static void apply(Document& d, const Story& v) {
        if (auto* s = d.story(v.id)) *s = v; else d.stories.push_back(v);
    }
};
struct SetStyleSize : Command {
    size_t index; double size, old = 0;
    SetStyleSize(size_t i, double s) : index(i), size(s) {}
    void execute(Document& d) override { old = d.styles[index].sizePt; d.styles[index].sizePt = size; }
    void undo(Document& d) override { d.styles[index].sizePt = old; }
};
class History {
    std::vector<std::unique_ptr<Command>> m_done, m_undone;
    QElapsedTimer m_timer;
public:
    void run(Document& d, std::unique_ptr<Command> c);
    void undo(Document& d);
    void redo(Document& d);
};
