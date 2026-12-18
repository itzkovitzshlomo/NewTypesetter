#pragma once
#include "document/Document.h"
#include "typography/TextEngine.h"

// Real text: embeds the TrueType font; each line carries its logical text (ActualText).
bool exportPdf(const Document& doc, const TextEngine& engine, const QString& path);
