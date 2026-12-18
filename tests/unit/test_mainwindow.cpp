#include <QtTest>
#include "ui/MainWindow.h"
#include "document/Document.h"
#include "typography/TextEngine.h"
#include "import/Docx.h"
#include "export/Pdf.h"
#include "persistence/Autosave.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

class TestMainWindow : public QObject {
    Q_OBJECT
private slots:
    void hasTitle() { QCOMPARE(MainWindow().windowTitle(), QStringLiteral("כתר חדש")); }
    void addsTab() { MainWindow w; const int n = w.tabCount(); w.newTab(); QCOMPARE(w.tabCount(), n + 1); }
    void roundTripAndUndo() {
        Document d = Document::create();
        History h;
        h.run(d, std::make_unique<AddPage>());
        const auto saved = d.toJson();
        QCOMPARE(Document::fromJson(saved)->toJson(), saved);
        h.undo(d); QCOMPARE(d.pages.size(), 1u);
        h.redo(d); QCOMPARE(d.toJson(), saved);
        QVERIFY(!Document::fromJson("x"));
    }
    void editFrame() {
        Document d = Document::create();
        History h;
        const Frame a{"f", "l", 1, 2, 3, 4};
        Frame b = a; b.x = 9;
        h.run(d, std::make_unique<EditFrame>(0, std::nullopt, a));
        h.run(d, std::make_unique<EditFrame>(0, a, b));
        h.run(d, std::make_unique<EditFrame>(0, b, std::nullopt));
        QVERIFY(d.pages[0].frames.empty());
        h.undo(d); QCOMPARE(d.pages[0].frames[0].x, 9.0);
        h.undo(d); QCOMPARE(d.pages[0].frames[0].x, 1.0);
        h.undo(d); QVERIFY(d.pages[0].frames.empty());
    }
    void hebrewTextSurvives() {
        Document d = Document::create();
        d.stories.push_back({"s", {}});
        History h;
        const QString text = QStringLiteral("בְּרֵאשִׁ֖ית abc (12).\nשורה");
        h.run(d, std::make_unique<EditText>("s", 0, "", text));
        auto loaded = Document::fromJson(d.toJson());
        QCOMPARE(loaded->story("s")->text, text);
        h.undo(d); QVERIFY(d.story("s")->text.isEmpty());
        h.redo(d); QCOMPARE(d.story("s")->text, text);
    }
    void shaping() {
        TextEngine e(TextEngine::defaultFont(), 14);
        QVERIFY(e.valid());
        const auto rtl = e.layout(QStringLiteral("אב"), 200, 100);
        QCOMPARE(rtl.glyphs.front().cluster, 1); // visual left is the logical second letter
        for (const auto& g : e.layout(QStringLiteral("בְּ"), 200, 100).glyphs) QCOMPARE(g.cluster, 0);
        QVERIFY(e.layout(QStringLiteral("שלום שלום שלום"), 50, 200).lines > 1);
        QVERIFY(e.layout(QStringLiteral("שלום"), 200, 5).overflow);
        QVERIFY(!e.outline(rtl.glyphs.front().id, 14).isEmpty());
    }
    void mainFrameThreads() {
        Document d = Document::create();
        History h;
        h.run(d, std::make_unique<AddMainFrames>());
        h.run(d, std::make_unique<AddPage>());
        QVERIFY(Document::hasMain(d.pages[1]));
        h.undo(d); h.undo(d); QVERIFY(d.pages[0].frames.empty());
        TextEngine e(TextEngine::defaultFont(), 14);
        const QString text = QStringLiteral("אחת\nשתיים\nשלוש");
        const auto first = e.layout(text, 200, 25);
        QVERIFY(first.overflow);
        QCOMPARE(first.end, 4);
        QCOMPARE(e.layout(text, 200, 25, first.end).end, 10);
        QVERIFY(!e.layout(text, 200, 25, 10).overflow);
    }
    void autoPages() {
        TextEngine e(TextEngine::defaultFont(), 14);
        const QString text = QStringLiteral("אחת\nשתיים\nשלוש");
        QCOMPARE(e.framesNeeded(text, 200, 25, 0), 3);
        QCOMPARE(e.framesNeeded(text, 200, 5, 0), 0);
        Document d = Document::create();
        History h;
        auto b = std::make_unique<Batch>();
        b->items.push_back(std::make_unique<AddPage>());
        b->items.push_back(std::make_unique<AddPage>());
        h.run(d, std::move(b));
        QCOMPARE(d.pages.size(), 3u);
        h.undo(d); QCOMPARE(d.pages.size(), 1u);
    }
    void settingsMoveMainFrame() {
        Document d = Document::create();
        History h;
        h.run(d, std::make_unique<AddMainFrames>());
        auto s = d.settings;
        s.marginTopPt = 100;
        h.run(d, std::make_unique<SetSettings>(d.settings, s));
        QCOMPARE(d.pages[0].frames[0].y, 100.0);
        h.undo(d);
        QCOMPARE(d.pages[0].frames[0].y, DocumentSettings().marginTopPt);
    }
    void justifyAndWidows() {
        TextEngine e(TextEngine::defaultFont(), 14);
        const auto j = e.layout(QStringLiteral("שלום שלום שלום שלום"), 100, 200);
        double left = 100;
        for (const auto& g : j.glyphs)
            if (g.y < 18) left = std::min(left, g.x);
        QVERIFY(left < 1);
        const auto w = e.layout(QStringLiteral("שלום שלום שלום שלום"), 50, 55);
        QCOMPARE(w.lines, 2); // 3 would fit, but the 4th must not be alone
    }
    void columns() {
        Document d = Document::create();
        d.settings.columnCount = 2;
        d.settings.marginInsidePt = 80;
        const auto right = d.mainFrames(0), left = d.mainFrames(1);
        QVERIFY(right[0].x > right[1].x); // reading order: right column first
        QCOMPARE(left[1].x - right[1].x, 80 - d.settings.marginOutsidePt);
        History h;
        h.run(d, std::make_unique<AddMainFrames>());
        h.run(d, std::make_unique<AddPage>());
        QCOMPARE(d.pages[1].frames.size(), 2u);
    }
    void styles() {
        TextEngine e(TextEngine::defaultFont(), 12);
        const auto r = e.layout(QStringLiteral("א\nב"), 100, 100, 0, {{24, true}, {12, false}});
        QCOMPARE(r.glyphs[0].size, 24.0);
        QVERIFY(r.glyphs[0].x > 30 && r.glyphs[0].x < 60);
        Document d = Document::create();
        History h;
        h.run(d, std::make_unique<SetStory>(Story{"s", {}}, Story{"s", "a\nb", {1, 0}}));
        h.run(d, std::make_unique<SetStyleSize>(1, 30));
        const auto l = Document::fromJson(d.toJson());
        QCOMPARE(l->stories[0].styles, (std::vector<int>{1, 0}));
        QCOMPARE(l->styles[1].sizePt, 30.0);
    }
    void importDocx() {
        const auto c = readDocx(QStringLiteral(FIXTURES "/sample.docx"));
        QVERIFY(c);
        QCOMPARE(c->text, QStringLiteral("כותרת\nבְּרֵאשִׁית ברא"));
        QCOMPARE(c->styles, (std::vector<int>{1, 0}));
        QVERIFY(!readDocx("missing.docx"));
    }
    void autosaveRoundTrip() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Document d = Document::create();
        d.stories.push_back({"s", QStringLiteral("בְּרֵאשִׁית ברא")});
        const QByteArray json = d.toJson();
        QVERIFY(autosave::write(tmp.path(), d.id, QStringLiteral("C:/work/book.ktr"), json));
        const auto found = autosave::pending(tmp.path());
        QCOMPARE(found.size(), 1u);
        QCOMPARE(found[0].originalPath, QStringLiteral("C:/work/book.ktr"));
        QCOMPARE(found[0].json, json);
        QVERIFY(autosave::remove(tmp.path(), d.id));
        QVERIFY(autosave::pending(tmp.path()).empty());
    }
    void autosaveIgnoresForeignFiles() {
        QTemporaryDir tmp;
        QFile junk(tmp.filePath("x.autosave"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("not json");
        junk.close();
        QVERIFY(autosave::pending(tmp.path()).empty());
    }
    void fromJsonToleratesShortStyleList() {
        Document d = Document::create();
        QJsonObject o = QJsonDocument::fromJson(d.toJson()).object();
        o[QStringLiteral("styleSizes")] = QJsonArray{12};
        const auto loaded = Document::fromJson(QJsonDocument(o).toJson());
        QVERIFY(loaded);
        QCOMPARE(loaded->styles[0].sizePt, 12.0);
        QCOMPARE(loaded->styles[1].sizePt, Document().styles[1].sizePt);
    }
    void pdf() {
        Document d = Document::create();
        History h;
        h.run(d, std::make_unique<AddMainFrames>());
        h.run(d, std::make_unique<SetStory>(Story{"main", {}},
              Story{"main", QStringLiteral("כותרת\nבְּרֵאשִׁית ברא אלהים abc 123"), {1, 0}}));
        TextEngine e(TextEngine::defaultFont(), 12);
        const QString path = qEnvironmentVariable("PDF_OUT", QDir::tempPath() + "/t.pdf");
        QVERIFY(exportPdf(d, e, path));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly) && f.readAll().startsWith("%PDF"));
    }
};
QTEST_MAIN(TestMainWindow)
#include "test_mainwindow.moc"
