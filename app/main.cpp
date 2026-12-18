#include <QApplication>
#include <QStyleFactory>
#include "infrastructure/Logging.h"
#include "ui/MainWindow.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName("NewTypesetter");
    app.setApplicationName("NewTypesetter");
    app.setLayoutDirection(Qt::RightToLeft);
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette dark(QColor(48, 50, 56), QColor(34, 36, 41)); // button, window
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        dark.setColor(role, QColor(222, 222, 222));
    dark.setColor(QPalette::Base, QColor(26, 28, 32));
    dark.setColor(QPalette::Mid, QColor(42, 44, 49));
    dark.setColor(QPalette::Highlight, QColor(226, 163, 25));
    dark.setColor(QPalette::HighlightedText, Qt::black);
    app.setPalette(dark);
    logging::init();
    MainWindow window;
    window.show();
    return app.exec();
}
