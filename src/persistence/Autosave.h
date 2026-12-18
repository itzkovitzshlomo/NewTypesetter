#pragma once
#include <QByteArray>
#include <QString>
#include <vector>

// Autosave copies of unsaved documents. The real file is never touched here:
// a copy is written atomically (QSaveFile) and removed after a successful save or close.
namespace autosave {

struct Entry {
    QString file;          // full path of the autosave file
    QString originalPath;  // where the document was saved before, empty if never saved
    QByteArray json;       // document content in project format
};

QString directory(); // <AppData>/autosave

bool write(const QString& dir, const QString& docId, const QString& originalPath, const QByteArray& json);
bool remove(const QString& dir, const QString& docId);
std::vector<Entry> pending(const QString& dir);

} // namespace autosave
