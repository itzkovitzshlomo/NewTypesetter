#include <QtTest>
#include "document/Document.h"
#include "typography/TextEngine.h"
#include "typography/TextNavigation.h"

class TestTextEditing : public QObject {
    Q_OBJECT
private slots:
    void graphemesKeepMarksWithBase() {
        // bet, dagesh, alef: the dagesh belongs to the bet
        const QString s = QString::fromUtf8("\xD7\x91\xD6\xBC\xD7\x90");
        QCOMPARE(int(s.size()), 3);
        QCOMPARE(text::nextGrapheme(s, 0), 2);
        QCOMPARE(text::nextGrapheme(s, 2), 3);
        QCOMPARE(text::nextGrapheme(s, 3), 3);
        QCOMPARE(text::prevGrapheme(s, 3), 2);
        QCOMPARE(text::prevGrapheme(s, 2), 0);
    }
    void wordAndParagraphBoundaries() {
        const QString word = QStringLiteral("שלום עולם");
        const auto w = text::wordAt(word, 1);
        QCOMPARE(w.begin, 0);
        QCOMPARE(w.end, 4);
        const QString paras = QStringLiteral("אחת\nשתיים");
        const auto p = text::paragraphAt(paras, 6);
        QCOMPARE(p.begin, 4);
        QCOMPARE(p.end, int(paras.size()));
    }
    void directionFollowsFirstStrongCharacter() {
        QVERIFY(text::rtlAt(QStringLiteral("שלום"), 0));
        QVERIFY(!text::rtlAt(QStringLiteral("hello"), 0));
        QVERIFY(text::rtlAt(QStringLiteral("abc\nשלום"), 5));
    }
    void caretAndHitTestAgree() {
        TextEngine e(TextEngine::defaultFont(), 14);
        QVERIFY(e.valid());
        const QString s = QStringLiteral("אב");
        const TextLayout L = e.layout(s, 200, 100);
        const auto start = text::caretFor(L, 0);
        QVERIFY(start.has_value());
        const auto h0 = text::hitTest(s, L, QPointF(start->x, start->baseline - 2));
        QVERIFY(h0.has_value());
        QCOMPARE(*h0, 0);
        const auto end = text::caretFor(L, 2);
        QVERIFY(end.has_value());
        const auto h2 = text::hitTest(s, L, QPointF(end->x, end->baseline - 2));
        QVERIFY(h2.has_value());
        QCOMPARE(*h2, 2);
    }
    void styleFollowsLineBreaks() {
        Document d = Document::create();
        d.stories.push_back({"s", QStringLiteral("אבג\nדהו"), {1, 0}});
        History h;
        h.run(d, std::make_unique<EditText>(QString("s"), 1, QString(), QStringLiteral("\n")));
        QCOMPARE(d.story("s")->text, QStringLiteral("א\nבג\nדהו"));
        QCOMPARE(d.story("s")->styles, (std::vector<int>{1, 1, 0}));
        h.undo(d);
        QCOMPARE(d.story("s")->text, QStringLiteral("אבג\nדהו"));
        QCOMPARE(d.story("s")->styles, (std::vector<int>{1, 0}));
    }
    void removingBreakDropsItsStyle() {
        Document d = Document::create();
        d.stories.push_back({"s", QStringLiteral("א\nב"), {1, 2}});
        History h;
        h.run(d, std::make_unique<EditText>(QString("s"), 1, QStringLiteral("\n"), QString()));
        QCOMPARE(d.story("s")->text, QStringLiteral("אב"));
        QCOMPARE(d.story("s")->styles, (std::vector<int>{1}));
        h.undo(d);
        QCOMPARE(d.story("s")->styles, (std::vector<int>{1, 2}));
    }
    void typingInOneWordIsOneUndoStep() {
        Document d = Document::create();
        d.stories.push_back({"s", {}, {}});
        History h;
        h.run(d, std::make_unique<EditText>(QString("s"), 0, QString(), QStringLiteral("א")));
        h.run(d, std::make_unique<EditText>(QString("s"), 1, QString(), QStringLiteral("ב")));
        h.run(d, std::make_unique<EditText>(QString("s"), 2, QString(), QStringLiteral("ג")));
        QCOMPARE(d.story("s")->text, QStringLiteral("אבג"));
        h.undo(d);
        QVERIFY(d.story("s")->text.isEmpty());
        h.redo(d);
        QCOMPARE(d.story("s")->text, QStringLiteral("אבג"));
    }
};
QTEST_MAIN(TestTextEditing)
#include "test_text_editing.moc"
