#include "MainWindow.h"
#include "Canvas.h"
#include "import/Docx.h"
#include "ui/MasterDialog.h"
#include <QtWidgets>
#include <QCloseEvent>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QTimer>
#include "persistence/Autosave.h"
#include <algorithm>

MainWindow::MainWindow() {
    setWindowTitle(QStringLiteral("כתר חדש"));
    resize(1100, 750);

    m_tabs = new QTabWidget;
    m_tabs->setTabsClosable(true);
    m_tabs->setDocumentMode(true);
    setCentralWidget(m_tabs);
    m_zoomLabel = new QLabel;
    statusBar()->addPermanentWidget(m_zoomLabel);

    auto showZoom = [this] {
        m_zoomLabel->setText(canvas() ? QString::number(qRound(canvas()->zoom() * 100)) + '%' : QString());
    };
    connect(m_tabs, &QTabWidget::currentChanged, this, showZoom);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { refresh(); });
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int i) { closeTab(i); });

    auto add = [this](QMenu* menu, const QString& text, const QKeySequence& key, auto fn) {
        QAction* a = menu->addAction(text);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    QMenu* file = menuBar()->addMenu(QStringLiteral("קובץ"));
    add(file, QStringLiteral("חדש"), QKeySequence::New, [this] { newTab(); });
    add(file, QStringLiteral("סגירת לשונית"), QKeySequence::Close, [this] { closeTab(m_tabs->currentIndex()); });
    add(file, QStringLiteral("פתיחה"), QKeySequence::Open, [this] {
        const QString p = QFileDialog::getOpenFileName(this, {}, {}, "*.ktr");
        if (!p.isEmpty() && !open(p)) QMessageBox::warning(this, {}, QStringLiteral("לא ניתן לפתוח את הקובץ"));
    });
    add(file, QStringLiteral("ייבוא Word"), QKeySequence("Ctrl+D"), [this] { importWord(); });
    add(file, QStringLiteral("ייצוא PDF"), QKeySequence("Ctrl+E"), [this] { if (canvas()) canvas()->exportToPdf(); });
    add(file, QStringLiteral("שמירה"), QKeySequence::Save, [this] { if (canvas()) save(canvas(), false); });
    add(file, QStringLiteral("שמירה בשם"), QKeySequence("Ctrl+Shift+S"), [this] { if (canvas()) save(canvas(), true); });
    add(file, QStringLiteral("יציאה"), QKeySequence::Quit, [this] { close(); });

    auto edit = [this](auto fn) { if (auto* c = canvas()) { fn(*c); refresh(); } };
    QMenu* editMenu = menuBar()->addMenu(QStringLiteral("עריכה"));
    add(editMenu, QStringLiteral("ביטול"), QKeySequence::Undo, [edit] { edit([](Canvas& c) { c.history.undo(c.doc); c.afterHistoryStep(); }); });
    add(editMenu, QStringLiteral("חזרה"), QKeySequence("Ctrl+Y"), [edit] { edit([](Canvas& c) { c.history.redo(c.doc); c.afterHistoryStep(); }); });
    add(editMenu, QStringLiteral("מחיקה"), QKeySequence::Delete, [edit] { edit([](Canvas& c) { c.deleteSelected(); }); });
    m_editingOnly = {
        add(editMenu, QStringLiteral("בחירת הכול"), QKeySequence::SelectAll, [this] { if (canvas()) canvas()->selectAll(); }),
        add(editMenu, QStringLiteral("גזירה"), QKeySequence::Cut, [this] { if (canvas()) canvas()->cut(); }),
        add(editMenu, QStringLiteral("העתקה"), QKeySequence::Copy, [this] { if (canvas()) canvas()->copy(); }),
        add(editMenu, QStringLiteral("הדבקה"), QKeySequence::Paste, [this] { if (canvas()) canvas()->paste(); }),
    };
    add(editMenu, QStringLiteral("חיפוש והחלפה"), QKeySequence::Find, [this] { if (canvas()) canvas()->findReplace(); });
    QMenu* layout = menuBar()->addMenu(QStringLiteral("פריסה"));
    add(layout, QStringLiteral("הוספת עמוד"), QKeySequence("Ctrl+Shift+P"), [edit] {
        edit([](Canvas& c) { c.history.run(c.doc, std::make_unique<AddPage>()); });
    });

    add(layout, QStringLiteral("עמוד קודם"), QKeySequence("PgUp"), [edit] { edit([](Canvas& c) { c.goToPage(-1); }); });
    add(layout, QStringLiteral("עמוד הבא"), QKeySequence("PgDown"), [edit] { edit([](Canvas& c) { c.goToPage(1); }); });

    QMenu* textMenu = menuBar()->addMenu(QStringLiteral("טקסט"));
    add(textMenu, QStringLiteral("עריכת סגנון"), QKeySequence(), [this] { if (canvas()) canvas()->editStyle(); });
    add(textMenu, QStringLiteral("סגנונות פסקאות..."), QKeySequence(), [this] { if (canvas()) canvas()->editParagraphs(); });

    QMenu* view = menuBar()->addMenu(QStringLiteral("תצוגה"));
    add(view, QStringLiteral("הגדלה"), QKeySequence::ZoomIn, [this] { if (canvas()) canvas()->zoomBy(1.25); });
    add(view, QStringLiteral("הקטנה"), QKeySequence::ZoomOut, [this] { if (canvas()) canvas()->zoomBy(0.8); });
    add(view, QStringLiteral("התאמה לעמוד"), QKeySequence("Ctrl+0"), [this] { if (canvas()) canvas()->fitPage(); });

    auto* tools = new QToolBar(QStringLiteral("כלים"));
    tools->setObjectName("tools");
    addToolBar(Qt::RightToolBarArea, tools);
    auto* group = new QActionGroup(this);
    auto addTool = [&](const QString& text, const char* key, Canvas::Tool tool) {
        QAction* a = tools->addAction(text);
        a->setShortcut(QKeySequence(key));
        a->setCheckable(true);
        a->setData(int(tool));
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, tool] { if (canvas()) canvas()->setTool(tool); });
        return a;
    };
    addTool(QStringLiteral("בחירה"), "V", Canvas::Tool::Select)->setChecked(true);
    QAction* textTool = addTool(QStringLiteral("טקסט"), "T", Canvas::Tool::Text);
    addTool(QStringLiteral("מלבן"), "M", Canvas::Tool::Rect);
    addTool(QStringLiteral("יד"), "H", Canvas::Tool::Hand);
    addTool(QStringLiteral("זום"), "Z", Canvas::Tool::Zoom);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this, group] {
        if (canvas()) canvas()->setTool(Canvas::Tool(group->checkedAction()->data().toInt()));
    });

    QAction* mainFrame = tools->addAction(QStringLiteral("מסגרת טקסט ראשית"));
    mainFrame->setVisible(false);
    connect(textTool, &QAction::toggled, mainFrame, &QAction::setVisible);
    connect(mainFrame, &QAction::triggered, this, [this] { if (canvas()) canvas()->addMainFrames(); });

    auto* dock = new QDockWidget(QStringLiteral("מידע"));
    dock->setObjectName("info");
    m_info = new QLabel;
    dock->setWidget(m_info);
    addDockWidget(Qt::LeftDockWidgetArea, dock);

    auto* pagesDock = new QDockWidget(QStringLiteral("עמודים"));
    pagesDock->setObjectName("pages");
    m_pages = new QListWidget;
    pagesDock->setWidget(m_pages);
    addDockWidget(Qt::LeftDockWidgetArea, pagesDock);
    connect(m_pages, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (auto* c = canvas()) c->goToPage(m_pages->row(item) - c->pageIndex());
    });
    add(layout, QStringLiteral("הגדרות עמוד"), QKeySequence("Ctrl+Alt+P"), [this] { if (canvas()) canvas()->pageSetup(); });
    add(layout, QStringLiteral("מאסטרים ומספור עמודים..."), QKeySequence(), [this] {
        if (!canvas()) return;
        MasterDialog dialog(canvas(), this);
        dialog.exec();
        refresh();
    });

    QMenu* window = menuBar()->addMenu(QStringLiteral("חלון"));
    window->addAction(dock->toggleViewAction());
    window->addAction(pagesDock->toggleViewAction());
    window->addAction(tools->toggleViewAction());

    newTab();
    refresh();
    QSettings s;
    restoreGeometry(s.value("geometry").toByteArray());
    restoreState(s.value("state").toByteArray());

    auto* autosaveTimer = new QTimer(this);
    autosaveTimer->setInterval(30 * 1000);
    connect(autosaveTimer, &QTimer::timeout, this, &MainWindow::autosaveAll);
    autosaveTimer->start();
    QTimer::singleShot(0, this, &MainWindow::recoverAutosaves);
}

void MainWindow::newTab() {
    auto* c = new Canvas;
    connect(c, &Canvas::zoomChanged, this, [this, c](double z) {
        if (c == canvas()) m_zoomLabel->setText(QString::number(qRound(z * 100)) + '%');
    });
    connect(c, &Canvas::changed, this, [this] { refresh(); });
    connect(c, &Canvas::editingChanged, this, [this] { updateEditActions(); });
    m_tabs->setCurrentIndex(m_tabs->addTab(c, QStringLiteral("ללא שם %1").arg(++m_counter)));
    m_zoomLabel->setText("100%");
}

int MainWindow::tabCount() const { return m_tabs->count(); }

Canvas* MainWindow::canvas() const { return qobject_cast<Canvas*>(m_tabs->currentWidget()); }

void MainWindow::refresh() {
    updateEditActions();
    auto* c = canvas();
    if (!c) {
        if (m_pages) m_pages->clear();
        if (m_info) m_info->clear();
        return statusBar()->clearMessage();
    }
    if (m_pages) {
        m_pages->clear();
        for (size_t i = 0; i < c->doc.pages.size(); ++i) {
            QString label = QStringLiteral("עמוד %1").arg(c->doc.pageNumber(i));
            if (const MasterPage* m = c->doc.master(c->doc.masterIdFor(i))) label += QStringLiteral(" · ") + m->name;
            m_pages->addItem(label);
        }
        m_pages->setCurrentRow(c->pageIndex());
    }
    if (m_info)
        m_info->setText(QStringLiteral("גודל עמוד (מ\"מ): %1 × %2")
            .arg(qRound(c->doc.settings.pageWidthPt * 25.4 / 72)).arg(qRound(c->doc.settings.pageHeightPt * 25.4 / 72)));
    const QString name = c->path.isEmpty() ? m_tabs->tabText(m_tabs->currentIndex()).remove('*')
                                           : QFileInfo(c->path).fileName();
    m_tabs->setTabText(m_tabs->currentIndex(), name + (c->dirty() ? "*" : ""));
    statusBar()->showMessage(QStringLiteral("עמוד %1 מתוך %2").arg(c->pageIndex() + 1).arg(c->doc.pages.size()));
}

void MainWindow::updateEditActions() {
    const bool on = canvas() && canvas()->editing();
    for (QAction* a : m_editingOnly) a->setEnabled(on);
}

bool MainWindow::open(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    auto doc = Document::fromJson(f.readAll());
    if (!doc) return false;
    newTab();
    canvas()->doc = std::move(*doc);
    canvas()->saved = canvas()->doc.toJson();
    canvas()->path = path;
    refresh();
    return true;
}

void MainWindow::importWord() {
    const QString path = QFileDialog::getOpenFileName(this, {}, {}, "*.docx");
    if (path.isEmpty()) return;
    const auto content = readDocx(path);
    if (!content) {
        QMessageBox::warning(this, {}, QStringLiteral("לא ניתן לקרוא את הקובץ"));
        return;
    }
    const auto headings = std::count_if(content->styles.begin(), content->styles.end(), [](int s) { return s > 0; });
    const QString summary = QStringLiteral("פסקאות: %1\nכותרות: %2\nתווים: %3\n\nלא יובא:\n%4\n\nליצור מסמך חדש?")
        .arg(content->styles.size()).arg(headings).arg(content->text.size()).arg(content->warnings.join('\n'));
    if (QMessageBox::question(this, QStringLiteral("ייבוא Word"), summary) != QMessageBox::Yes) return;
    newTab();
    Canvas* c = canvas();
    c->history.run(c->doc, std::make_unique<AddMainFrames>());
    c->setStory(Story{Document::MainStory, {}}, Story{Document::MainStory, content->text, content->styles});
}

void MainWindow::autosaveAll() {
    const QString dir = autosave::directory();
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto* c = qobject_cast<Canvas*>(m_tabs->widget(i));
        if (c && c->dirty()) autosave::write(dir, c->doc.id, c->path, c->doc.toJson());
    }
}

void MainWindow::recoverAutosaves() {
    const QString dir = autosave::directory();
    const auto found = autosave::pending(dir);
    if (found.empty()) return;
    const auto answer = QMessageBox::question(this, QStringLiteral("שחזור"),
        QStringLiteral("נמצאו %1 מסמכים שלא נשמרו בסגירה קודמת. לשחזר אותם?").arg(int(found.size())),
        QMessageBox::Yes | QMessageBox::No);
    for (const auto& entry : found) {
        if (answer != QMessageBox::Yes) { QFile::remove(entry.file); continue; }
        auto doc = Document::fromJson(entry.json);
        if (!doc) continue; // kept on disk so nothing is lost silently
        newTab();
        Canvas* c = canvas();
        c->doc = std::move(*doc);
        c->path = entry.originalPath;
        c->saved.clear(); // restored tabs show as having unsaved changes
    }
    refresh();
}

bool MainWindow::save(Canvas* c, bool as) {
    QString p = c->path;
    if (as || p.isEmpty()) p = QFileDialog::getSaveFileName(this, {}, p, "*.ktr");
    if (p.isEmpty()) return false;
    if (!p.endsWith(".ktr")) p += ".ktr";
    const QByteArray data = c->doc.toJson();
    QSaveFile f(p);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        QMessageBox::warning(this, {}, QStringLiteral("השמירה נכשלה"));
        return false;
    }
    c->path = p;
    c->saved = data;
    autosave::remove(autosave::directory(), c->doc.id);
    refresh();
    return true;
}

bool MainWindow::closeTab(int index) {
    auto* c = qobject_cast<Canvas*>(m_tabs->widget(index));
    if (!c) return false;
    if (c->dirty()) {
        m_tabs->setCurrentIndex(index);
        const auto r = QMessageBox::question(this, {}, QStringLiteral("לשמור את השינויים?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        if (r == QMessageBox::Cancel || (r == QMessageBox::Save && !save(c, false))) return false;
    }
    autosave::remove(autosave::directory(), c->doc.id);
    delete c;
    return true;
}

void MainWindow::closeEvent(QCloseEvent* e) {
    while (m_tabs->count())
        if (!closeTab(0)) return e->ignore();
    QSettings s;
    s.setValue("geometry", saveGeometry());
    s.setValue("state", saveState());
    QMainWindow::closeEvent(e);
}
