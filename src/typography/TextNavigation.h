#pragma once
#include "typography/TextEngine.h"
#include <QPointF>
#include <QString>
#include <optional>

// Caret, hit testing and text boundaries on top of TextLayout.
// Indices are UTF-16 positions in the story text. A grapheme keeps its marks
// (nikud, cantillation) with the base letter, so the caret never splits them.
namespace text {

struct Range { int begin = 0, end = 0; };
struct Caret { double x = 0, baseline = 0, size = 0; };

int nextGrapheme(const QString& s, int i);
int prevGrapheme(const QString& s, int i);
Range wordAt(const QString& s, int i);
Range paragraphAt(const QString& s, int i);
bool rtlAt(const QString& s, int i);                       // direction of the paragraph at i
Range lineAt(const TextLayout& layout, int i, const QString& s); // visual line, else paragraph

// Caret before logical index "index", in layout coordinates.
std::optional<Caret> caretFor(const TextLayout& layout, int index);
// Logical index nearest to p in layout coordinates.
std::optional<int> hitTest(const QString& s, const TextLayout& layout, QPointF p);

} // namespace text
