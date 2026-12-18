#pragma once
#include <QMainWindow>
#include <vector>

class Canvas;
class QLabel;
class QListWidget;
class QTabWidget;
class QAction;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    void newTab();
    int tabCount() const;
    bool open(const QString& path);
protected:
    void closeEvent(QCloseEvent*) override;
private:
    Canvas* canvas() const;
    void importWord();
    bool save(Canvas* c, bool as);
    bool closeTab(int index);
    void refresh();
    void autosaveAll();
    void recoverAutosaves();
    void updateEditActions();
    std::vector<QAction*> m_editingOnly; // enabled only while a text is being edited
    QTabWidget* m_tabs;
    QLabel* m_zoomLabel;
    QLabel* m_info = nullptr;
    QListWidget* m_pages = nullptr;
    int m_counter = 0;
};
