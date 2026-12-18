#pragma once
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <optional>
#include <vector>
#include "document/Document.h"
#include "typography/TextEngine.h"
#include "typography/TextNavigation.h"

class Canvas : public QWidget {
    Q_OBJECT
public:
    enum class Tool { Select, Text, Rect, Hand, Zoom };
    explicit Canvas(QWidget* parent = nullptr);
    void setTool(Tool tool);
    void zoomBy(double factor);
    void fitPage();
    void deleteSelected();      // the selected text while editing, else the selected frame
    void addMainFrames();
    void pageSetup();
    void editStyle();
    void editParagraphs();      // dialog: paragraph styles of the edited story
    void exportToPdf();
    void setStory(const Story& before, const Story& after);
    void goToPage(int delta);
    int pageIndex() const;

    // Text editing. While editing, keys go to the story text.
    bool editing() const { return !m_editStory.isEmpty(); }
    void endTextEdit();
    void selectAll();
    void copy();
    void cut();
    void paste();
    void findReplace();
    void afterHistoryStep();    // call after undo or redo
    void notifyChanged() { update(); emit changed(); }

    Document doc = Document::create();
    History history;
    QString path;
    QByteArray saved = doc.toJson();
    bool dirty() const { return doc.toJson() != saved; }
    double zoom() const { return m_zoom; }
signals:
    void zoomChanged(double zoom);
    void changed();
    void editingChanged();
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool event(QEvent*) override;
private:
    // A frame of the current page with its layout. Master frames are read-only.
    struct Placed { Frame frame; QRectF view; TextLayout text; bool main = false; bool master = false; };
    struct CaretLoc { size_t item; text::Caret pos; };
    struct TextHit { QString frameId, storyId; int index; };

    QRectF pageRect() const;
    QPointF toPage(QPointF p) const { return (p - pageRect().topLeft()) / m_zoom; }
    QRectF toView(const Frame& f) const;
    std::optional<Frame> selected() const;
    int threadStart(size_t page) const;
    std::vector<Placed> placed(size_t page) const;
    std::optional<CaretLoc> caretIn(const std::vector<Placed>& items, int index) const;
    text::Caret caretOr(const Placed& item, int index) const;
    std::optional<TextHit> textHit(QPointF pos) const;
    void replaceText(int from, int to, const QString& with);
    void growMainStory();
    int pagesNeeded() const;
    int pageOfIndex(int index) const;
    void selectRange(const QString& storyId, int from, int to);
    void verticalMove(int dir, bool extend);
    bool findNext(const QString& needle);
    void replaceCurrent(const QString& needle, const QString& with);
    void replaceEvery(const QString& needle, const QString& with);

    TextEngine m_text{TextEngine::defaultFont(), 14};
    Tool m_tool = Tool::Select;
    int m_page = 0;
    QString m_selected;
    std::optional<Frame> m_before, m_preview;
    QPointF m_anchor;
    bool m_resize = false;
    double m_zoom = 1.0;
    QPointF m_pan, m_last;
    // Text editing state: the story, and the selection as anchor and head (UTF-16 indices).
    QString m_editStory;
    int m_textAnchor = 0, m_textHead = 0;
    bool m_textDrag = false, m_caretOn = true;
    QTimer m_blink;
    QElapsedTimer m_clickTimer;
    QPointF m_clickPos;
    int m_clicks = 0;
};
