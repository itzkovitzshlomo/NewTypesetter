#include "Logging.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QStandardPaths>
#include <QTextStream>

static QFile file;

static void handler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    QTextStream(&file) << QDateTime::currentDateTime().toString(Qt::ISODate)
                       << ' ' << int(type) << ' ' << msg << '\n';
    file.flush();
}

void logging::init() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    file.setFileName(dir + "/app.log");
    if (file.open(QIODevice::Append | QIODevice::Text))
        qInstallMessageHandler(handler);
}
