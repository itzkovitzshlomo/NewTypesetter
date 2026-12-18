#pragma once
#include "document/Document.h"
#include <algorithm>
#include <cstddef>

// Master pages and page numbering. Every command here undoes through History.

// New master from frames. Each frame gets its own story. Text is copied for frames that
// hold text; a frame on the main story stays empty, because a master frame is not threaded.
inline MasterPage makeMasterFrom(const Document& d, const std::vector<Frame>& frames, QString name,
                                 std::vector<Story>& stories) {
    MasterPage m{Document::newId(), std::move(name), {}};
    for (Frame f : frames) {
        const QString storyId = Document::newId();
        const Story* src = d.story(f.storyId);
        if (src && f.storyId != Document::MainStory) stories.push_back({storyId, src->text, src->styles});
        else stories.push_back({storyId, {}, {}});
        f.id = Document::newId();
        f.storyId = storyId;
        m.frames.push_back(f);
    }
    return m;
}

struct AddMaster : Command {
    MasterPage master;
    std::vector<Story> stories;
    AddMaster(MasterPage m, std::vector<Story> s) : master(std::move(m)), stories(std::move(s)) {}
    void execute(Document& d) override {
        for (const auto& s : stories) d.stories.push_back(s);
        d.masters.push_back(master);
    }
    void undo(Document& d) override {
        std::erase_if(d.masters, [&](const MasterPage& m) { return m.id == master.id; });
        for (const auto& s : stories) std::erase_if(d.stories, [&](const Story& t) { return t.id == s.id; });
    }
};

// Removes a master. Pages that used it fall back to the default, and the default
// slots are cleared. Undo restores all of it, including the master's story text.
struct RemoveMaster : Command {
    QString id;
    MasterPage saved;
    size_t index = 0;
    std::vector<std::pair<size_t, QString>> pages;
    QString rightBefore, leftBefore;
    std::vector<Story> stories;
    explicit RemoveMaster(QString masterId) : id(std::move(masterId)) {}
    void execute(Document& d) override {
        const auto it = std::find_if(d.masters.begin(), d.masters.end(), [&](const MasterPage& m) { return m.id == id; });
        if (it == d.masters.end()) return;
        index = size_t(it - d.masters.begin());
        saved = *it;
        pages.clear();
        stories.clear();
        for (size_t i = 0; i < d.pages.size(); ++i)
            if (d.pages[i].masterId == id) {
                pages.push_back({i, id});
                d.pages[i].masterId.clear();
            }
        rightBefore = d.rightMasterId;
        leftBefore = d.leftMasterId;
        if (d.rightMasterId == id) d.rightMasterId.clear();
        if (d.leftMasterId == id) d.leftMasterId.clear();
        for (const Frame& f : saved.frames) {
            if (const Story* s = d.story(f.storyId)) stories.push_back(*s);
            std::erase_if(d.stories, [&](const Story& t) { return t.id == f.storyId; });
        }
        d.masters.erase(d.masters.begin() + std::ptrdiff_t(index));
    }
    void undo(Document& d) override {
        for (const auto& s : stories) d.stories.push_back(s);
        d.masters.insert(d.masters.begin() + std::ptrdiff_t(index), saved);
        for (const auto& [i, m] : pages)
            if (i < d.pages.size()) d.pages[i].masterId = m;
        d.rightMasterId = rightBefore;
        d.leftMasterId = leftBefore;
    }
};

struct RenameMaster : Command {
    QString id, before, after;
    RenameMaster(QString i, QString a) : id(std::move(i)), after(std::move(a)) {}
    void execute(Document& d) override {
        if (auto* m = d.master(id)) { before = m->name; m->name = after; }
    }
    void undo(Document& d) override {
        if (auto* m = d.master(id)) m->name = before;
    }
};

// Sets the master of the given pages. An empty master means "default for the page's side".
struct SetPageMaster : Command {
    std::vector<size_t> pages;
    QString after;
    std::vector<std::pair<size_t, QString>> before;
    SetPageMaster(std::vector<size_t> p, QString a) : pages(std::move(p)), after(std::move(a)) {}
    void execute(Document& d) override {
        before.clear();
        for (size_t i : pages)
            if (i < d.pages.size()) {
                before.push_back({i, d.pages[i].masterId});
                d.pages[i].masterId = after;
            }
    }
    void undo(Document& d) override {
        for (const auto& [i, m] : before) d.pages[i].masterId = m;
    }
};

// Default master of the right-hand (true) or left-hand (false) pages.
struct SetDefaultMaster : Command {
    bool right;
    QString after, before;
    SetDefaultMaster(bool r, QString a) : right(r), after(std::move(a)) {}
    void execute(Document& d) override {
        QString& slot = right ? d.rightMasterId : d.leftMasterId;
        before = slot;
        slot = after;
    }
    void undo(Document& d) override { (right ? d.rightMasterId : d.leftMasterId) = before; }
};

struct SetFirstPageNumber : Command {
    int after, before = 1;
    explicit SetFirstPageNumber(int a) : after(a) {}
    void execute(Document& d) override { before = d.firstPageNumber; d.firstPageNumber = after; }
    void undo(Document& d) override { d.firstPageNumber = before; }
};
