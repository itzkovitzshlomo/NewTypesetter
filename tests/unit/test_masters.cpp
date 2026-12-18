#include <QtTest>
#include "document/Document.h"
#include "pages/MasterCommands.h"

class TestMasters : public QObject {
    Q_OBJECT
private slots:
    void defaultMasterFollowsPageSide() {
        Document d = Document::create();
        d.pages.push_back({Document::newId(), {}, {}});
        d.rightMasterId = QStringLiteral("R");
        d.leftMasterId = QStringLiteral("L");
        QCOMPARE(d.masterIdFor(0), QStringLiteral("R"));
        QCOMPARE(d.masterIdFor(1), QStringLiteral("L"));
        d.pages[1].masterId = QStringLiteral("X");
        QCOMPARE(d.masterIdFor(1), QStringLiteral("X"));
    }
    void pageNumbersStartWhereSet() {
        Document d = Document::create();
        d.firstPageNumber = 5;
        QCOMPARE(d.pageNumber(0), 5);
        QCOMPARE(d.pageNumber(2), 7);
        const QString header = QString(QChar(PageNumberVariable)) + QStringLiteral(" כותרת");
        QCOMPARE(d.substituted(header, 2), QStringLiteral("7 כותרת"));
    }
    void removeMasterUndoRestoresPagesAndText() {
        Document d = Document::create();
        d.stories.push_back({"s", QStringLiteral("טקסט"), {}});
        History h;
        std::vector<Story> stories;
        const MasterPage m = makeMasterFrom(d, {Frame{"f", "l", 1, 2, 30, 40, "s"}}, QStringLiteral("M"), stories);
        const QString storyId = m.frames[0].storyId;
        h.run(d, std::make_unique<AddMaster>(m, stories));
        h.run(d, std::make_unique<SetPageMaster>(std::vector<size_t>{0}, m.id));
        QCOMPARE(d.pages[0].masterId, m.id);
        QCOMPARE(d.masterFrames(0).size(), size_t(1));
        QCOMPARE(d.story(storyId)->text, QStringLiteral("טקסט"));

        h.run(d, std::make_unique<RemoveMaster>(m.id));
        QVERIFY(d.master(m.id) == nullptr);
        QVERIFY(d.pages[0].masterId.isEmpty());
        QVERIFY(d.story(storyId) == nullptr);

        h.undo(d);
        QVERIFY(d.master(m.id) != nullptr);
        QCOMPARE(d.pages[0].masterId, m.id);
        QVERIFY(d.story(storyId) != nullptr);
    }
    void masterTextCopiesOnlyForTextFrames() {
        Document d = Document::create();
        d.stories.push_back({"main", QStringLiteral("גוף"), {}});
        d.stories.push_back({"s", QStringLiteral("כותרת"), {}});
        std::vector<Story> stories;
        const MasterPage m = makeMasterFrom(d, {Frame{"a", "l", 0, 0, 1, 1, Document::MainStory},
                                                Frame{"b", "l", 0, 0, 1, 1, "s"}}, QStringLiteral("M"), stories);
        QCOMPARE(stories[0].text, QString());
        QCOMPARE(stories[1].text, QStringLiteral("כותרת"));
        QVERIFY(stories[0].id != Document::MainStory);
    }
    void masterAndNumberingSurviveJson() {
        Document d = Document::create();
        d.firstPageNumber = 3;
        d.rightMasterId = QStringLiteral("M");
        d.masters.push_back(MasterPage{QStringLiteral("M"), QStringLiteral("name"),
                                       {Frame{"f", "l", 1, 2, 3, 4, "s"}}});
        const QByteArray json = d.toJson();
        const auto loaded = Document::fromJson(json);
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->toJson(), json);
        QCOMPARE(loaded->masters.size(), size_t(1));
        QCOMPARE(loaded->firstPageNumber, 3);
        QCOMPARE(loaded->rightMasterId, QStringLiteral("M"));
    }
};
QTEST_MAIN(TestMasters)
#include "test_masters.moc"
