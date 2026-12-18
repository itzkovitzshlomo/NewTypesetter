#pragma once
#include <QDialog>

class Canvas;
class QListWidget;
class QSpinBox;

// Manages masters and page numbering. Every action is a command, so each one undoes.
class MasterDialog : public QDialog {
    Q_OBJECT
public:
    explicit MasterDialog(Canvas* canvas, QWidget* parent = nullptr);
private:
    void reload();
    QString currentId() const;   // empty: nothing chosen, or the "default" entry
    bool hasSelection() const;
    void create();
    void duplicate();
    void rename();
    void remove();
    void editText();
    void makeRightDefault() { setDefault(true); }
    void makeLeftDefault() { setDefault(false); }
    void setDefault(bool right);
    void apply();
    void setFirstNumber();
    void commit();

    Canvas* m_canvas;
    QListWidget* m_list;
    QSpinBox* m_from;
    QSpinBox* m_to;
    QSpinBox* m_first;
};
