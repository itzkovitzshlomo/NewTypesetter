#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// Semantic content is kept separate from visual frames and typography.
// Hebrew vowel points and cantillation remain Unicode combining marks in run.text.
enum class TorahTextRole {
    BiblicalText,
    Targum,
    Rashi,
    Tosafot,
    Ramban,
    Commentary,
    Heading,
    Note
};

enum class TorahWeight { Regular, Medium, Semibold, Bold };

struct TorahReference {
    QString book;
    int chapter = 0;
    int verse = 0;

    bool isValid() const {
        return !book.trimmed().isEmpty() && chapter > 0 && verse > 0;
    }
};

struct TorahTextRun {
    TorahTextRole role = TorahTextRole::BiblicalText;
    QString text;
    QString fontFamily;
    TorahWeight weight = TorahWeight::Regular;
    double sizePt = 12.0;
    QStringList links;
};

struct TorahUnit {
    TorahReference reference;
    QVector<TorahTextRun> runs;
    QString paragraphStyle;
};

struct TorahContentDocument {
    QString title;
    QVector<TorahUnit> units;

    bool isValid() const {
        if (title.trimmed().isEmpty() || units.isEmpty()) return false;
        for (const auto& unit : units) {
            if (!unit.reference.isValid() || unit.runs.isEmpty()) return false;
            for (const auto& run : unit.runs)
                if (run.text.isEmpty() || run.sizePt <= 0.0) return false;
        }
        return true;
    }

    QString plainText() const {
        QStringList verses;
        for (const auto& unit : units) {
            QStringList parts;
            for (const auto& run : unit.runs) parts.push_back(run.text);
            verses.push_back(parts.join(QString()));
        }
        return verses.join(QLatin1Char('\n'));
    }
};
