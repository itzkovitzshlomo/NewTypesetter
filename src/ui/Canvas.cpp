#include "Canvas.h"
#include "export/Pdf.h"
#include "layout/Formats.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTextBlock>
#include <QVBoxLayout>
#include <algorithm>

static constexpr double RULER = 22, PT_PER_MM = 72 / 25.4;

namespace {
// Selection highlight: one box per glyph run inside [lo, hi), line by line.
void drawSelection(QPainter& p, const TextLayout& layout, int lo, int hi) {
    if (lo == hi) return;
    for (const LineSpan& line : layout.spans) {
        if (line.end <= lo || line.begin >= hi) continue;
        QRectF box;
        bool any = false;
        for (size_t g = line.first; g < line.last; ++g) {
            const Glyph& gl = layout.glyphs[g];
            if (gl.cluster < lo || gl.cluster >= hi) continue;
            const QRectF cell(gl.x, gl.y - gl.size * 0.8, gl.advance, gl.size * 1.1);
            box = any ? box.united(cell) : cell;
            any = true;
        }
        if (any) p.fillRect(box, QColor(0, 120, 215, 90));
    }
}
} // namespace

Canvas::Canvas(QWidget* parent) : QWidget(parent) {
    setTool(Tool::Select);
    setFocusPolicy(Qt::StrongFocus);
    m_blink.setInterval(500);
    connect(&m_blink, &QTimer::timeout, this, [this] { m_caretOn = !m_caretOn; update(); });
}

void Canvas::setTool(Tool tool) {
    m_tool = tool;
    setCursor(tool == Tool::Hand ? Qt::OpenHandCursor : tool == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
}

void Canvas::zoomBy(double factor) {
    m_zoom = std::clamp(m_zoom * factor, 0.1, 16.0);
    emit zoomChanged(m_zoom);
    update();
}

void Canvas::fitPage() {
    m_pan = {};
    zoomBy(std::min((width() - RULER - 40) / doc.settings.pageWidthPt,
                    (height() - RULER - 40) / doc.settings.pageHeightPt) / m_zoom);
}

int Canvas::pageIndex() const { return std::clamp(m_page, 0, int(doc.pages.size()) - 1); }

void Canvas::goToPage(int delta) {
    m_page = std::clamp(pageIndex() + delta, 0, int(doc.pages.size()) - 1);
    m_selected.clear();
    m_preview.reset();
    update();
    emit changed();
}

QRectF Canvas::pageRect() const {
    const QSizeF size(doc.settings.pageWidthPt * m_zoom, doc.settings.pageHeightPt * m_zoom);
    const QPointF center = QPointF(width() - RULER, height() + RULER) / 2 + m_pan;
    return {center - QPointF(size.width(), size.height()) / 2, size};
}

QRectF Canvas::toView(const Frame& f) const {
    return {pageRect().topLeft() + QPointF(f.x, f.y) * m_zoom, QSizeF(f.w, f.h) * m_zoom};
}

std::optional<Frame> Canvas::selected() const {
    for (const auto& f : doc.pages[pageIndex()].frames)
        if (f.id == m_selected) return f;
    return std::nullopt;
}

void Canvas::deleteSelected() {
    if (editing()) {
        const Story* s = doc.story(m_editStory);
        if (!s) return;
        const int lo = std::min(m_textAnchor, m_textHead), hi = std::max(m_textAnchor, m_textHead);
        if (lo != hi) replaceText(lo, hi, {});
        else if (hi < int(s->text.size())) replaceText(hi, text::nextGrapheme(s->text, hi), {});
        return;
    }
    const auto f = selected();
    if (!f) return;
    history.run(doc, std::make_unique<EditFrame>(pageIndex(), f, std::nullopt));
    m_selected.clear();
    m_preview.reset();
    update();
    emit changed();
}

void Canvas::exportToPdf() {
    QString p = QFileDialog::getSaveFileName(this, {}, {}, "*.pdf");
    if (p.isEmpty()) return;
    if (!p.endsWith(".pdf")) p += ".pdf";
    if (!exportPdf(doc, m_text, p)) QMessageBox::warning(this, {}, QStringLiteral("הייצוא נכשל"));
}

void Canvas::editStyle() {
    QStringList names;
    for (const auto& st : doc.styles) names << st.name;
    bool ok = false;
    const QString name = QInputDialog::getItem(this, {}, QStringLiteral("סגנון"), names, 0, false, &ok);
    if (!ok) return;
    const int i = names.indexOf(name);
    const double size = QInputDialog::getDouble(this, {}, QStringLiteral("גודל (pt)"), doc.styles[i].sizePt, 4, 200, 1, &ok);
    if (!ok) return;
    history.run(doc, std::make_unique<SetStyleSize>(i, size));
    update();
    emit changed();
}

void Canvas::editParagraphs() {
    const QString storyId = editing() ? m_editStory : Document::MainStory;
    Story before{storyId, {}, {}};
    if (const Story* s = doc.story(storyId)) before = *s;

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("סגנונות פסקאות"));
    dialog.resize(500, 400);
    QVBoxLayout box(&dialog);
    QComboBox style;
    for (const auto& st : doc.styles) style.addItem(st.name);
    QPlainTextEdit edit;
    edit.setPlainText(before.text);
    int i = 0;
    for (auto b = edit.document()->begin(); b.isValid(); b = b.next(), ++i)
        b.setUserState(i < int(before.styles.size()) ? before.styles[i] : 0); // style travels with its block
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box.addWidget(&style);
    box.addWidget(&edit);
    box.addWidget(&buttons);
    connect(&edit, &QPlainTextEdit::cursorPositionChanged, &dialog, [&] {
        style.setCurrentIndex(std::max(0, edit.textCursor().block().userState()));
    });
    connect(&style, &QComboBox::activated, &dialog, [&](int n) { edit.textCursor().block().setUserState(n); });
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    Story after{storyId, edit.toPlainText(), {}};
    for (auto b = edit.document()->begin(); b.isValid(); b = b.next())
        after.styles.push_back(std::max(0, b.userState()));
    if (after.text == before.text && after.styles == before.styles) return;
    setStory(before, after);
}

// One undo step; adds pages when the main story does not fit.
void Canvas::setStory(const Story& before, const Story& after) {
    const QString storyId = after.id;
    auto batch = std::make_unique<Batch>();
    batch->items.push_back(std::make_unique<SetStory>(before, after));
    if (storyId == Document::MainStory) {
        const auto f = paraFormats(doc, after);
        int from = 0;
        bool fits = false;
        for (const auto& page : doc.pages)
            for (const auto& frame : page.frames)
                if (!fits && frame.storyId == storyId) {
                    const TextLayout r = m_text.layout(after.text, frame.w, frame.h, from, f);
                    from = r.end;
                    fits = !r.overflow;
                }
        const Frame m = doc.mainFrames(0).front();
        const int frames = fits ? 0 : m_text.framesNeeded(after.text, m.w, m.h, from, 1000, f);
        for (int n = (frames + doc.settings.columnCount - 1) / doc.settings.columnCount; n > 0; --n)
            batch->items.push_back(std::make_unique<AddPage>());
    }
    history.run(doc, std::move(batch));
    update();
    emit changed();
}

void Canvas::addMainFrames() {
    history.run(doc, std::make_unique<AddMainFrames>());
    update();
    emit changed();
}

void Canvas::pageSetup() {
    constexpr double MM = 72 / 25.4;
    DocumentSettings s = doc.settings;
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("הגדרות עמוד"));
    QFormLayout form(&dialog);
    auto field = [&](const QString& label, double pt, double min) {
        auto* box = new QDoubleSpinBox;
        box->setRange(min, 2000);
        box->setSuffix(QStringLiteral(" מ\"מ"));
        box->setValue(pt / MM);
        form.addRow(label, box);
        return box;
    };
    auto* w = field(QStringLiteral("רוחב"), s.pageWidthPt, 20);
    auto* h = field(QStringLiteral("גובה"), s.pageHeightPt, 20);
    auto* top = field(QStringLiteral("שוליים עליונים"), s.marginTopPt, 0);
    auto* bottom = field(QStringLiteral("שוליים תחתונים"), s.marginBottomPt, 0);
    auto* inside = field(QStringLiteral("שוליים פנימיים"), s.marginInsidePt, 0);
    auto* outside = field(QStringLiteral("שוליים חיצוניים"), s.marginOutsidePt, 0);
    auto* columns = new QSpinBox;
    columns->setRange(1, 6);
    columns->setValue(s.columnCount);
    form.addRow(QStringLiteral("מספר טורים"), columns);
    auto* gap = field(QStringLiteral("רווח בין טורים"), s.columnGapPt, 0);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    if (inside->value() + outside->value() + (columns->value() - 1) * gap->value() + 10 > w->value() || top->value() + bottom->value() >= h->value()) return;
    s.pageWidthPt = w->value() * MM;
    s.pageHeightPt = h->value() * MM;
    s.marginTopPt = top->value() * MM;
    s.marginBottomPt = bottom->value() * MM;
    s.marginInsidePt = inside->value() * MM;
    s.marginOutsidePt = outside->value() * MM;
    s.columnCount = columns->value();
    s.columnGapPt = gap->value() * MM;
    history.run(doc, std::make_unique<SetSettings>(doc.settings, s));
    update();
    emit changed();
}

// Index in the main story where the given page begins.
int Canvas::threadStart(size_t page) const {
    int from = 0;
    for (size_t i = 0; i < page && i < doc.pages.size(); ++i)
        for (const auto& f : doc.pages[i].frames)
            if (f.storyId == Document::MainStory)
                if (const Story* s = doc.story(f.storyId))
                    from = m_text.layout(s->text, f.w, f.h, from, paraFormats(doc, *s)).end;
    return from;
}

// Frames of a page with their layout, master frames first (drawn underneath).
// Used by paint, hit testing and caret placement, so they always agree.
std::vector<Canvas::Placed> Canvas::placed(size_t page) const {
    std::vector<Placed> out;
    if (page >= doc.pages.size()) return out;
    int mainFrom = threadStart(page);
    auto add = [&](const Frame& f, bool master) {
        Frame g = (!master && f.id == m_selected && m_preview) ? *m_preview : f;
        Placed item{g, toView(g), TextLayout{}, false, master};
        if (const Story* s = doc.story(f.storyId)) {
            QString body = s->text;
            if (master) body = doc.substituted(body, page);
            const bool main = !master && f.storyId == Document::MainStory;
            item.main = main;
            item.text = m_text.layout(body, g.w, g.h, main ? mainFrom : 0, paraFormats(doc, *s));
            if (main) mainFrom = item.text.end;
        }
        out.push_back(std::move(item));
    };
    for (const Frame& f : doc.masterFrames(page)) add(f, true);
    for (const Frame& f : doc.pages[page].frames) add(f, false);
    return out;
}

// The edited story's frame that shows logical index "index" (the first one that does).
std::optional<Canvas::CaretLoc> Canvas::caretIn(const std::vector<Placed>& items, int index) const {
    std::optional<size_t> fallback;
    for (size_t i = 0; i < items.size(); ++i) {
        const Placed& it = items[i];
        if (it.master || it.frame.storyId != m_editStory) continue;
        fallback = i;
        const auto& spans = it.text.spans;
        if (spans.empty()) {
            if (index == 0) return CaretLoc{i, caretOr(it, index)};
            continue;
        }
        if (index >= spans.front().begin && index <= spans.back().end) return CaretLoc{i, caretOr(it, index)};
    }
    if (!fallback) return std::nullopt;
    return CaretLoc{*fallback, caretOr(items[*fallback], index)};
}

text::Caret Canvas::caretOr(const Placed& item, int index) const {
    if (const auto c = text::caretFor(item.text, index)) return *c;
    double size = 12; // empty frame: a line of the first paragraph style
    if (const Story* s = doc.story(m_editStory)) {
        const auto formats = paraFormats(doc, *s);
        if (!formats.empty()) size = formats.front().size;
    }
    return text::Caret{0, 0.9 * size, size};
}

std::optional<Canvas::TextHit> Canvas::textHit(QPointF pos) const {
    for (const Placed& it : placed(pageIndex())) {
        if (it.master || !it.view.contains(pos)) continue;
        const Story* s = doc.story(it.frame.storyId);
        const QPointF local = (pos - it.view.topLeft()) / m_zoom;
        const int index = text::hitTest(s ? s->text : QString(), it.text, local).value_or(0);
        return TextHit{it.frame.id, it.frame.storyId, index};
    }
    return std::nullopt;
}

// Replaces [from, to) of the edited story. Typing into the main story adds pages when needed.
void Canvas::replaceText(int from, int to, const QString& with) {
    const Story* s = doc.story(m_editStory);
    if (!s) return;
    if (from > to) std::swap(from, to);
    const QString removed = s->text.mid(from, to - from);
    history.run(doc, std::make_unique<EditText>(m_editStory, from, removed, with));
    m_textAnchor = m_textHead = from + int(with.size());
    if (m_editStory == Document::MainStory) growMainStory();
    m_caretOn = true;
    m_blink.start();
    notifyChanged();
}

void Canvas::growMainStory() {
    const int pages = pagesNeeded();
    if (pages <= 0) return;
    auto batch = std::make_unique<Batch>();
    for (int i = 0; i < pages; ++i) batch->items.push_back(std::make_unique<AddPage>());
    history.run(doc, std::move(batch));
}

// Pages the main story still needs after the last page.
int Canvas::pagesNeeded() const {
    const Story* main = doc.story(Document::MainStory);
    if (!main) return 0;
    const auto formats = paraFormats(doc, *main);
    const Frame m = doc.mainFrames(0).front();
    const int frames = m_text.framesNeeded(main->text, m.w, m.h, threadStart(doc.pages.size()), 1000, formats);
    return (frames + doc.settings.columnCount - 1) / doc.settings.columnCount;
}

int Canvas::pageOfIndex(int index) const {
    for (size_t p = 0; p + 1 < doc.pages.size(); ++p)
        if (index < threadStart(p + 1)) return int(p);
    return int(doc.pages.size()) - 1;
}

void Canvas::selectRange(const QString& storyId, int from, int to) {
    m_editStory = storyId;
    m_textAnchor = from;
    m_textHead = to;
    m_caretOn = true;
    m_blink.start();
    setFocus();
    emit editingChanged();
    update();
}

void Canvas::endTextEdit() {
    if (!editing()) return;
    m_editStory.clear();
    m_textAnchor = m_textHead = 0;
    m_textDrag = false;
    m_blink.stop();
    m_caretOn = true;
    emit editingChanged();
    update();
}

void Canvas::selectAll() {
    if (!editing()) return;
    const Story* s = doc.story(m_editStory);
    m_textAnchor = 0;
    m_textHead = s ? int(s->text.size()) : 0;
    update();
}

void Canvas::copy() {
    const Story* s = doc.story(m_editStory);
    if (!editing() || !s) return;
    const int lo = std::min(m_textAnchor, m_textHead), hi = std::max(m_textAnchor, m_textHead);
    if (lo != hi) QGuiApplication::clipboard()->setText(s->text.mid(lo, hi - lo));
}

void Canvas::cut() {
    copy();
    const int lo = std::min(m_textAnchor, m_textHead), hi = std::max(m_textAnchor, m_textHead);
    if (editing() && lo != hi) replaceText(lo, hi, {});
}

void Canvas::paste() {
    if (!editing()) return;
    QString t = QGuiApplication::clipboard()->text();
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    t.replace(QChar('\r'), QChar('\n'));
    if (t.isEmpty()) return;
    replaceText(std::min(m_textAnchor, m_textHead), std::max(m_textAnchor, m_textHead), t);
}

void Canvas::afterHistoryStep() {
    if (editing()) {
        const Story* s = doc.story(m_editStory);
        if (!s) endTextEdit();
        else {
            const int n = int(s->text.size());
            m_textAnchor = std::clamp(m_textAnchor, 0, n);
            m_textHead = std::clamp(m_textHead, 0, n);
        }
    }
    update();
}

bool Canvas::findNext(const QString& needle) {
    if (needle.isEmpty()) return false;
    const QString storyId = editing() ? m_editStory : Document::MainStory;
    const Story* s = doc.story(storyId);
    if (!s) return false;
    const int from = editing() ? std::max(m_textAnchor, m_textHead) : 0;
    int at = s->text.indexOf(needle, from, Qt::CaseInsensitive);
    if (at < 0) at = s->text.indexOf(needle, 0, Qt::CaseInsensitive); // wrap around
    if (at < 0) return false;
    if (storyId == Document::MainStory) m_page = pageOfIndex(at);
    selectRange(storyId, at, at + int(needle.size()));
    return true;
}

void Canvas::replaceCurrent(const QString& needle, const QString& with) {
    if (!editing() || needle.isEmpty()) return;
    const Story* s = doc.story(m_editStory);
    if (!s) return;
    const int lo = std::min(m_textAnchor, m_textHead), hi = std::max(m_textAnchor, m_textHead);
    if (hi - lo == int(needle.size()) && s->text.mid(lo, hi - lo).compare(needle, Qt::CaseInsensitive) == 0)
        replaceText(lo, hi, with);
    findNext(needle);
}

void Canvas::replaceEvery(const QString& needle, const QString& with) {
    if (needle.isEmpty()) return;
    const QString storyId = editing() ? m_editStory : Document::MainStory;
    const Story* s = doc.story(storyId);
    if (!s) return;
    std::vector<int> hits;
    for (int i = s->text.indexOf(needle, 0, Qt::CaseInsensitive); i >= 0;
         i = s->text.indexOf(needle, i + int(needle.size()), Qt::CaseInsensitive))
        hits.push_back(i);
    if (hits.empty()) return;
    // Last match first, so every earlier position stays valid while the batch runs.
    auto batch = std::make_unique<Batch>();
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        batch->items.push_back(std::make_unique<EditText>(storyId, *it, s->text.mid(*it, needle.size()), with));
    history.run(doc, std::move(batch));
    if (storyId == Document::MainStory) growMainStory();
    notifyChanged();
}

void Canvas::findReplace() {
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("חיפוש והחלפה"));
    auto* find = new QLineEdit(&dialog);
    auto* with = new QLineEdit(&dialog);
    QFormLayout form(&dialog);
    form.addRow(QStringLiteral("חיפוש"), find);
    form.addRow(QStringLiteral("החלפה ב"), with);
    auto* next = new QPushButton(QStringLiteral("מצא הבא"), &dialog);
    auto* replaceOne = new QPushButton(QStringLiteral("החלף"), &dialog);
    auto* replaceAll = new QPushButton(QStringLiteral("החלף הכול"), &dialog);
    auto* done = new QPushButton(QStringLiteral("סגירה"), &dialog);
    auto* row = new QHBoxLayout;
    row->addWidget(next);
    row->addWidget(replaceOne);
    row->addWidget(replaceAll);
    row->addWidget(done);
    form.addRow(row);
    connect(next, &QPushButton::clicked, &dialog, [this, find] { findNext(find->text()); });
    connect(replaceOne, &QPushButton::clicked, &dialog, [this, find, with] { replaceCurrent(find->text(), with->text()); });
    connect(replaceAll, &QPushButton::clicked, &dialog, [this, find, with] { replaceEvery(find->text(), with->text()); });
    connect(done, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void Canvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), palette().mid());
    const QRectF page = pageRect();
    p.fillRect(page, Qt::white);
    p.setPen(QPen(Qt::magenta, 0, Qt::DashLine));
    for (const Frame& column : doc.mainFrames(pageIndex())) p.drawRect(toView(column));

    const auto items = placed(pageIndex());
    QString lastMain;
    for (const auto& f : doc.pages[pageIndex()].frames)
        if (f.storyId == Document::MainStory) lastMain = f.id;
    std::optional<CaretLoc> caret;
    if (editing() && m_caretOn) caret = caretIn(items, m_textHead);

    for (size_t i = 0; i < items.size(); ++i) {
        const Placed& it = items[i];
        const bool sel = !it.master && it.frame.id == m_selected;
        const QRectF r = it.view;
        p.setPen(it.master ? QPen(Qt::darkGray, 1, Qt::DashLine) : QPen(sel ? Qt::blue : Qt::black, 1));
        p.drawRect(r);
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(r.topLeft());
        p.scale(m_zoom, m_zoom);
        if (editing() && !it.master && it.frame.storyId == m_editStory)
            drawSelection(p, it.text, std::min(m_textAnchor, m_textHead), std::max(m_textAnchor, m_textHead));
        for (const Glyph& glyph : it.text.glyphs)
            p.fillPath(m_text.outline(glyph.id, glyph.size).translated(glyph.x, glyph.y), Qt::black);
        if (caret && caret->item == i)
            p.fillRect(QRectF(caret->pos.x - 0.4, caret->pos.baseline - caret->pos.size * 0.8, 1.0,
                              caret->pos.size * 1.1), Qt::black);
        p.restore();
        if (it.text.overflow && !(it.main && (it.frame.id != lastMain || pageIndex() + 1 < int(doc.pages.size()))))
            p.fillRect(QRectF(r.bottomLeft() - QPointF(0, 10), QSizeF(10, 10)), Qt::red);
        if (sel)
            for (const QPointF& k : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
                p.fillRect(QRectF(k - QPointF(4, 4), QSizeF(8, 8)), Qt::blue);
    }
    if (m_preview && !m_before) p.drawRect(toView(*m_preview));
    p.setPen(palette().windowText().color());

    // Rulers in mm, origin at the page's top-right corner (RTL)
    p.fillRect(QRectF(0, 0, width(), RULER), palette().window());
    p.fillRect(QRectF(width() - RULER, 0, RULER, height()), palette().window());
    const double step = PT_PER_MM * m_zoom * (m_zoom < 0.5 ? 50 : m_zoom < 2 ? 20 : 10);
    const int mm = m_zoom < 0.5 ? 50 : m_zoom < 2 ? 20 : 10;
    for (int i = 0; page.right() - i * step > 0; ++i) {
        const double x = page.right() - i * step;
        if (x > width() - RULER) continue;
        p.drawLine(QPointF(x, RULER - 6), QPointF(x, RULER));
        p.drawText(QPointF(x - 20, 12), QString::number(i * mm));
    }
    for (int i = 0; page.top() + i * step < height(); ++i) {
        const double y = page.top() + i * step;
        if (y < RULER) continue;
        p.drawLine(QPointF(width() - RULER, y), QPointF(width() - RULER + 5, y));
        p.drawText(QPointF(width() - RULER + 2, y + 12), QString::number(i * mm));
    }
}

void Canvas::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const QPointF pos = e->position();
    m_last = pos;
    m_before.reset();
    m_preview.reset();
    m_resize = false;
    m_textDrag = false;
    if (m_tool == Tool::Zoom) return zoomBy(e->modifiers() & Qt::AltModifier ? 0.8 : 1.25);

    if (m_tool == Tool::Text) {
        if (const auto hit = textHit(pos)) {
            const bool extend = (e->modifiers() & Qt::ShiftModifier) && editing() && hit->storyId == m_editStory;
            if (!extend) m_selected = hit->frameId;
            // One click places the caret, two select a word, three a paragraph.
            if (m_clickTimer.isValid() && m_clickTimer.elapsed() < QApplication::doubleClickInterval()
                && (pos - m_clickPos).manhattanLength() < 5)
                m_clicks = m_clicks % 3 + 1;
            else
                m_clicks = 1;
            m_clickTimer.restart();
            m_clickPos = pos;
            const Story* s = doc.story(hit->storyId);
            const QString body = s ? s->text : QString();
            text::Range r{hit->index, hit->index};
            if (m_clicks == 2) r = text::wordAt(body, hit->index);
            else if (m_clicks == 3) r = text::paragraphAt(body, hit->index);
            m_textDrag = m_clicks == 1;
            if (extend) selectRange(hit->storyId, m_textAnchor, hit->index);
            else selectRange(hit->storyId, r.begin, r.end);
            return;
        }
    }
    if (editing()) endTextEdit();

    if (m_tool == Tool::Rect || m_tool == Tool::Text) {
        m_selected.clear();
        m_anchor = toPage(pos);
        m_preview = Frame{Document::newId(), doc.layers.empty() ? QString() : doc.layers[0].id,
                          m_anchor.x(), m_anchor.y(), 0, 0};
        m_preview->storyId = m_preview->id;
    } else if (m_tool == Tool::Select) {
        if (const auto f = selected()) {
            const QRectF r = toView(*f);
            const QPointF corners[] = {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()};
            for (int i = 0; i < 4; ++i)
                if ((corners[i] - pos).manhattanLength() < 10) {
                    m_resize = true;
                    m_anchor = toPage(corners[3 - i]);
                    m_before = f;
                }
        }
        if (!m_resize) {
            m_selected.clear();
            for (const auto& f : doc.pages[pageIndex()].frames)
                if (toView(f).contains(pos)) { m_selected = f.id; m_before = f; } // topmost wins
            m_anchor = toPage(pos);
        }
    }
    update();
}

void Canvas::mouseMoveEvent(QMouseEvent* e) {
    if (!(e->buttons() & Qt::LeftButton)) return;
    if (m_textDrag && editing()) {
        if (const auto hit = textHit(e->position()); hit && hit->storyId == m_editStory) {
            m_textHead = hit->index;
            update();
        }
        return;
    }
    if (m_tool == Tool::Hand) {
        m_pan += e->position() - m_last;
        m_last = e->position();
        return update();
    }
    if ((e->position() - m_last).manhattanLength() < 3 && !m_preview) return;
    const QPointF now = toPage(e->position());
    if (m_tool == Tool::Rect || m_tool == Tool::Text || (m_tool == Tool::Select && m_resize)) {
        const auto base = m_before ? m_before : m_preview;
        if (!base) return;
        const QRectF r = QRectF(m_anchor, now).normalized();
        m_preview = base;
        m_preview->x = r.x(); m_preview->y = r.y(); m_preview->w = r.width(); m_preview->h = r.height();
    } else if (m_tool == Tool::Select && m_before) {
        m_preview = m_before;
        m_preview->x += now.x() - m_anchor.x();
        m_preview->y += now.y() - m_anchor.y();
    }
    update();
}

void Canvas::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    m_textDrag = false;
    if (m_preview && m_preview->w >= 1 && m_preview->h >= 1) {
        const QString frameId = m_preview->id;
        if (m_tool == Tool::Text) {
            // A new text frame comes with its own empty story, one undo step.
            const QString storyId = m_preview->storyId;
            auto batch = std::make_unique<Batch>();
            batch->items.push_back(std::make_unique<EditFrame>(pageIndex(), m_before, m_preview));
            batch->items.push_back(std::make_unique<SetStory>(Story{storyId, {}, {}}, Story{storyId, {}, {}}));
            history.run(doc, std::move(batch));
            m_selected = frameId;
            m_preview.reset();
            m_before.reset();
            selectRange(storyId, 0, 0);
            emit changed();
            return;
        }
        history.run(doc, std::make_unique<EditFrame>(pageIndex(), m_before, m_preview));
        m_selected = frameId;
        emit changed();
    }
    m_before.reset();
    m_preview.reset();
    update();
}

void Canvas::verticalMove(int dir, bool extend) {
    const auto items = placed(pageIndex());
    const auto loc = caretIn(items, m_textHead);
    if (!loc) return;
    const Placed& item = items[loc->item];
    const auto& spans = item.text.spans;
    // Line of the head, then the neighbouring line in the same frame.
    size_t line = spans.size();
    for (size_t k = 0; k < spans.size() && line == spans.size(); ++k)
        if (spans[k].begin <= m_textHead && m_textHead < spans[k].end) line = k;
    for (size_t k = 0; k < spans.size() && line == spans.size(); ++k)
        if (spans[k].end == m_textHead) line = k;
    if (line == spans.size()) return;
    const long long target = (long long)line + dir;
    if (target < 0 || target >= (long long)spans.size()) return;
    const LineSpan& t = spans[size_t(target)];
    const Story* s = doc.story(m_editStory);
    const auto hit = text::hitTest(s ? s->text : QString(), item.text,
                                   QPointF(loc->pos.x, t.baseline - t.size * 0.35));
    if (!hit) return;
    m_textHead = *hit;
    if (!extend) m_textAnchor = m_textHead;
}

bool Canvas::event(QEvent* e) {
    // Letters go to the text instead of to the tool shortcuts (V, T, H, Z, M) while editing.
    if (e->type() == QEvent::ShortcutOverride && editing()) {
        const auto* k = static_cast<QKeyEvent*>(e);
        const QString t = k->text();
        if (!t.isEmpty() && t.at(0).isPrint() && !(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

void Canvas::keyPressEvent(QKeyEvent* e) {
    if (!editing()) return QWidget::keyPressEvent(e);
    const Story* s = doc.story(m_editStory);
    const QString body = s ? s->text : QString();
    const bool extend = bool(e->modifiers() & Qt::ShiftModifier);
    const bool ctrl = bool(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
    const int lo = std::min(m_textAnchor, m_textHead), hi = std::max(m_textAnchor, m_textHead);
    const bool rtl = text::rtlAt(body, m_textHead);

    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_Right: {
        // Left moves to the earlier character in LTR text and to the later one in RTL text.
        const bool forward = (e->key() == Qt::Key_Right) != rtl;
        int to = forward ? text::nextGrapheme(body, m_textHead) : text::prevGrapheme(body, m_textHead);
        if (!extend && lo != hi) to = forward ? hi : lo;
        m_textHead = to;
        if (!extend) m_textAnchor = to;
        break;
    }
    case Qt::Key_Up: verticalMove(-1, extend); break;
    case Qt::Key_Down: verticalMove(1, extend); break;
    case Qt::Key_Home:
    case Qt::Key_End: {
        const auto items = placed(pageIndex());
        const auto loc = caretIn(items, m_textHead);
        const text::Range line = loc ? text::lineAt(items[loc->item].text, m_textHead, body)
                                     : text::paragraphAt(body, m_textHead);
        const int to = e->key() == Qt::Key_Home ? line.begin : line.end;
        m_textHead = to;
        if (!extend) m_textAnchor = to;
        break;
    }
    case Qt::Key_Backspace:
        if (lo != hi) replaceText(lo, hi, {});
        else if (m_textHead > 0) replaceText(text::prevGrapheme(body, m_textHead), m_textHead, {});
        break;
    case Qt::Key_Delete:
        deleteSelected();
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        replaceText(lo, hi, QStringLiteral("\n"));
        break;
    case Qt::Key_Escape:
        endTextEdit();
        return;
    default: {
        const QString t = e->text();
        if (ctrl || t.isEmpty() || !t.at(0).isPrint()) return QWidget::keyPressEvent(e);
        replaceText(lo, hi, t);
        return;
    }
    }
    m_caretOn = true;
    m_blink.start();
    update();
}
