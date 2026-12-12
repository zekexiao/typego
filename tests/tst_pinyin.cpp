#include <QtTest>

#include "utils/PinyinConverter.h"

class TstPinyin : public QObject
{
    Q_OBJECT

private slots:
    void convert_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("full");
        QTest::addColumn<QString>("initials");
        using namespace Qt::StringLiterals;
        QTest::newRow("empty") << QString() << QString() << QString();
        QTest::newRow("han") << u"中文"_s << u"zhongwen"_s << u"zw"_s;
        QTest::newRow("welding") << u"焊接"_s << u"hanjie"_s << u"hj"_s;
        QTest::newRow("software") << u"软件"_s << u"ruanjian"_s << u"rj"_s;
        QTest::newRow("latin") << u"TypeGo"_s << u"typego"_s << u"typego"_s;
        QTest::newRow("mixed") << u"A中B"_s << u"azhongb"_s << u"azb"_s;
        QTest::newRow("punctuation") << u"1-中"_s << u"1-zhong"_s << u"z"_s;
        QTest::newRow("surrogates") << u"中\U00020000文"_s << u"zhongwen"_s << u"zw"_s;
        QTest::newRow("bounds") << u"一龠鿿"_s << u"yiyue鿿"_s << u"yy鿿"_s;
    }

    void convert()
    {
        QFETCH(QString, text);
        QFETCH(QString, full);
        QFETCH(QString, initials);
        const auto keys = PinyinConverter::convert(text);
        QCOMPARE(keys.full, full);
        QCOMPARE(keys.initials, initials);
    }
};

QTEST_GUILESS_MAIN(TstPinyin)

#include "tst_pinyin.moc"
