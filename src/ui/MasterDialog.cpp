#include "MasterDialog.h"
#include "Canvas.h"
#include "pages/MasterCommands.h"
#include <QComboBox>
#include <QLineEdit>
#include <algorithm>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <memory>

MasterDialog::MasterDialog(Canvas* canvas, QWidget* parent) : QDialog(parent), m_canvas(canvas) {
    setWindowTitle(QStringLiteral("מאסטרים ומספור עמודים"));
    resize(560, 480);
    auto* root = new QVBoxLayout(this);
    m_list = new QListWidget;
    root->addWidget(m_list);

    const int pageCount = int(std::max<size_t>(1, m_canvas->doc.pages.size()));
    auto* row1 = new QHBoxLayout;
    auto button = [this](QHBoxLayout* into, const QString& text, void (MasterDialog::*slot)()) {
        auto* b = new QPushButton(text);
        connect(b, &QPushButton::clicked, this, slot);
        into->addWidget(b);
    };
    button(row1, QStringLiteral("חדש מהעמוד הנוכחי"), &MasterDialog::create);
    button(row1, QStringLiteral("שכפול"), &MasterDialog::duplicate);
    button(row1, QStringLiteral("שינוי שם"), &MasterDialog::rename);
    button(row1, QStringLiteral("מחיקה"), &MasterDialog::remove);
    button(row1, QStringLiteral("עריכת טקסט"), &MasterDialog::editText);
    root->addLayout(row1);

    auto* row2 = new QHBoxLayout;
    button(row2, QStringLiteral("ברירת מחדל לעמודי ימין"), &MasterDialog::makeRightDefault);
    button(row2, QStringLiteral("ברירת מחדל לעמודי שמאל"), &MasterDialog::makeLeftDefault);
    root->addLayout(row2);

    auto* row3 = new QHBoxLayout;
    m_from = new QSpinBox;
    m_to = new QSpinBox;
    for (QSpinBox* b : {m_from, m_to}) b->setRange(1, pageCount);
    m_from->setValue(m_canvas->pageIndex() + 1);
    m_to->setValue(m_canvas->pageIndex() + 1);
    row3->addWidget(new QLabel(QStringLiteral("החלה על עמודים")));
    row3->addWidget(m_from);
    row3->addWidget(new QLabel(QStringLiteral("עד")));
    row3->addWidget(m_to);
    button(row3, QStringLiteral("החל את המאסטר הנבחר"), &MasterDialog::apply);
    root->addLayout(row3);

    auto* row4 = new QHBoxLayout;
    m_first = new QSpinBox;
    m_first->setRange(1, 99999);
    m_first->setValue(m_canvas->doc.firstPageNumber);
    row4->addWidget(new QLabel(QStringLiteral("מספר העמוד הראשון")));
    row4->addWidget(m_first);
    button(row4, QStringLiteral("החל מספור"), &MasterDialog::setFirstNumber);
    root->addLayout(row4);

    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::accept);
    root->addWidget(close);
    reload();
}

QString MasterDialog::currentId() const {
    const auto* item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

bool MasterDialog::hasSelection() const { return m_list->currentItem() != nullptr; }

void MasterDialog::reload() {
    const QString keep = currentId();
    m_list->clear();
    auto* none = new QListWidgetItem(QStringLiteral("(ברירת מחדל לפי צד העמוד)"));
    none->setData(Qt::UserRole, QString());
    m_list->addItem(none);
    const Document& d = m_canvas->doc;
    for (const auto& m : d.masters) {
        int uses = 0;
        for (size_t i = 0; i < d.pages.size(); ++i)
            if (d.masterIdFor(i) == m.id) ++uses;
        QString label = m.name;
        if (d.rightMasterId == m.id) label += QStringLiteral(" [ימין]");
        if (d.leftMasterId == m.id) label += QStringLiteral(" [שמאל]");
        label += QStringLiteral(" — %1 עמודים").arg(uses);
        auto* item = new QListWidgetItem(label);
        item->setData(Qt::UserRole, m.id);
        m_list->addItem(item);
        if (m.id == keep) m_list->setCurrentItem(item);
    }
    if (!m_list->currentItem()) m_list->setCurrentRow(0);
}

void MasterDialog::commit() {
    m_canvas->notifyChanged();
    reload();
}

void MasterDialog::create() {
    bool ok = false;
    const QString name = QInputDialog::getText(this, {}, QStringLiteral("שם המאסטר"), QLineEdit::Normal,
                                               QStringLiteral("מאסטר חדש"), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    std::vector<Story> stories;
    const MasterPage m = makeMasterFrom(m_canvas->doc, m_canvas->doc.pages[m_canvas->pageIndex()].frames, name, stories);
    m_canvas->history.run(m_canvas->doc, std::make_unique<AddMaster>(m, std::move(stories)));
    commit();
}

void MasterDialog::duplicate() {
    const QString id = currentId();
    const MasterPage* src = m_canvas->doc.master(id);
    if (!src) return;
    std::vector<Story> stories;
    const MasterPage m = makeMasterFrom(m_canvas->doc, src->frames, src->name + QStringLiteral(" (עותק)"), stories);
    m_canvas->history.run(m_canvas->doc, std::make_unique<AddMaster>(m, std::move(stories)));
    commit();
}

void MasterDialog::rename() {
    const QString id = currentId();
    const MasterPage* m = m_canvas->doc.master(id);
    if (!m) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, {}, QStringLiteral("שם המאסטר"), QLineEdit::Normal,
                                               m->name, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    m_canvas->history.run(m_canvas->doc, std::make_unique<RenameMaster>(id, name));
    commit();
}

void MasterDialog::remove() {
    const QString id = currentId();
    if (!m_canvas->doc.master(id)) return;
    if (QMessageBox::question(this, {}, QStringLiteral("למחוק את המאסטר? העמודים שהשתמשו בו יחזרו לברירת המחדל.")) != QMessageBox::Yes)
        return;
    m_canvas->history.run(m_canvas->doc, std::make_unique<RemoveMaster>(id));
    commit();
}

void MasterDialog::editText() {
    Document& doc = m_canvas->doc;
    const QString id = currentId();
    const MasterPage* m = doc.master(id);
    if (!m) return;
    if (m->frames.empty()) {
        QMessageBox::information(this, {}, QStringLiteral("למאסטר אין מסגרות."));
        return;
    }
    const std::vector<Frame> frames = m->frames;
    std::vector<QString> texts;
    for (const Frame& f : frames) {
        const Story* s = doc.story(f.storyId);
        texts.push_back(s ? s->text : QString());
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("טקסט המאסטר"));
    QVBoxLayout box(&dlg);
    auto* frameBox = new QComboBox;
    for (size_t i = 0; i < frames.size(); ++i) frameBox->addItem(QStringLiteral("מסגרת %1").arg(i + 1));
    auto* edit = new QPlainTextEdit;
    edit->setPlainText(texts[0]);
    auto* insert = new QPushButton(QStringLiteral("הוספת מספר עמוד"));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box.addWidget(frameBox);
    box.addWidget(edit);
    box.addWidget(insert);
    box.addWidget(buttons);

    int current = 0;
    connect(frameBox, &QComboBox::currentIndexChanged, &dlg, [&](int n) {
        texts[size_t(current)] = edit->toPlainText();
        current = n;
        edit->setPlainText(texts[size_t(n)]);
    });
    connect(insert, &QPushButton::clicked, &dlg, [&] { edit->insertPlainText(QString(QChar(PageNumberVariable))); });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    texts[size_t(current)] = edit->toPlainText();

    auto batch = std::make_unique<Batch>();
    for (size_t i = 0; i < frames.size(); ++i) {
        const Story* s = doc.story(frames[i].storyId);
        const Story before{frames[i].storyId, s ? s->text : QString(), s ? s->styles : std::vector<int>{}};
        if (texts[i] == before.text) continue;
        Story after = before;
        after.text = texts[i];
        batch->items.push_back(std::make_unique<SetStory>(before, after));
    }
    if (batch->items.empty()) return;
    m_canvas->history.run(doc, std::move(batch));
    commit();
}

void MasterDialog::setDefault(bool right) {
    if (!hasSelection()) return;
    m_canvas->history.run(m_canvas->doc, std::make_unique<SetDefaultMaster>(right, currentId()));
    commit();
}

void MasterDialog::apply() {
    if (!hasSelection()) return;
    const int from = m_from->value() - 1, to = m_to->value() - 1;
    if (from > to) return;
    std::vector<size_t> pages;
    for (int i = from; i <= to && i < int(m_canvas->doc.pages.size()); ++i) pages.push_back(size_t(i));
    if (pages.empty()) return;
    m_canvas->history.run(m_canvas->doc, std::make_unique<SetPageMaster>(pages, currentId()));
    commit();
}

void MasterDialog::setFirstNumber() {
    m_canvas->history.run(m_canvas->doc, std::make_unique<SetFirstPageNumber>(m_first->value()));
    commit();
}
