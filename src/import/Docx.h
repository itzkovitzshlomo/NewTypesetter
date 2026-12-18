#pragma once
#include <QStringList>
#include <optional>
#include <vector>

struct DocxContent {
    QString text;            // "\n" between paragraphs
    std::vector<int> styles; // 0 body, 1 main heading, 2 subheading
    QStringList warnings;    // content that was not imported
};
std::optional<DocxContent> readDocx(const QString& path);
