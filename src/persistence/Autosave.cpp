#include "Autosave.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace autosave {
namespace {
constexpr auto kSuffix = ".autosave";
QString fileFor(const QString& dir, const QString& docId) { return QDir(dir).filePath(docId + kSuffix); }
}

QString directory() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/autosave");
}

bool write(const QString& dir, const QString& docId, const QString& originalPath, const QByteArray& json) {
    if (docId.isEmpty() || !QDir().mkpath(dir)) return false;
    const QByteArray wrapper = QJsonDocument(QJsonObject{{"path", originalPath},
                                                         {"document", QString::fromUtf8(json)}})
                                   .toJson(QJsonDocument::Compact);
    QSaveFile f(fileFor(dir, docId));
    return f.open(QIODevice::WriteOnly) && f.write(wrapper) == wrapper.size() && f.commit();
}

bool remove(const QString& dir, const QString& docId) {
    const QString file = fileFor(dir, docId);
    return !QFile::exists(file) || QFile::remove(file);
}

std::vector<Entry> pending(const QString& dir) {
    std::vector<Entry> out;
    const QFileInfoList files = QDir(dir).entryInfoList(QStringList{QStringLiteral("*") + kSuffix},
                                                        QDir::Files, QDir::Name);
    for (const QFileInfo& info : files) {
        QFile f(info.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        const QString doc = o[QStringLiteral("document")].toString();
        if (doc.isEmpty()) continue; // not an autosave we wrote
        out.push_back({info.absoluteFilePath(), o[QStringLiteral("path")].toString(), doc.toUtf8()});
    }
    return out;
}

} // namespace autosave
