#include <QtTest>
#include "document/TorahContent.h"

class TestTorahContent : public QObject {
    Q_OBJECT
private slots:
    void validatesStructuredVerse() {
        TorahContentDocument doc;
        doc.title = QStringLiteral("בראשית");
        TorahUnit unit;
        unit.reference = {QStringLiteral("בראשית"), 22, 1};
        unit.runs = {
            {TorahTextRole::BiblicalText, QStringLiteral("וַיְהִי אַחַר הַדְּבָרִים"), QStringLiteral("Torah"), TorahWeight::Bold, 18.0, {}},
            {TorahTextRole::Targum, QStringLiteral("וַהֲוָה בָּתַר פִּתְגָמַיָּא"), QStringLiteral("Targum"), TorahWeight::Regular, 11.0, {}},
            {TorahTextRole::Rashi, QStringLiteral("אחר הדברים"), QStringLiteral("Rashi"), TorahWeight::Regular, 10.0, {QStringLiteral("bereshit-22-1")}}
        };
        doc.units.push_back(unit);
        QVERIFY(doc.isValid());
        QCOMPARE(doc.plainText(), QStringLiteral("וַיְהִי אַחַר הַדְּבָרִיםוַהֲוָה בָּתַר פִּתְגָמַיָּאאחר הדברים"));
    }

    void rejectsMissingReferenceAndEmptyRun() {
        TorahContentDocument doc;
        doc.title = QStringLiteral("בראשית");
        TorahUnit unit;
        unit.reference = {QStringLiteral("בראשית"), 1, 0};
        unit.runs = {{TorahTextRole::BiblicalText, QString(), QString(), TorahWeight::Regular, 12.0, {}}};
        doc.units.push_back(unit);
        QVERIFY(!doc.isValid());
    }
};

QTEST_MAIN(TestTorahContent)
#include "test_torah_content.moc"
