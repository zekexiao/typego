#include <QtTest>
#include "plugins/AppPlugin.h"
#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

class TstAppSearch : public QObject
{
    Q_OBJECT

private slots:
    void appResultsAndPluginActions()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QList<AppItem> apps;
        for (const QString &name : {u"Code Editor"_s, u"Code"_s, u"计算器"_s}) {
            const QString path = name + u".lnk"_s;
            apps.append(AppItem{{name, path, u"Tools"_s, u"icon.png"_s},
                                AppMatcher::buildEntry(name, path, u"Tools"_s)});
        }
        AppLauncher launcher(nullptr, dir.path(), apps);
        QCOMPARE(launcher.search({}).first().name, u"Code Editor"_s);
        QCOMPARE(launcher.search(u"jsq"_s).first().name, u"计算器"_s);
        const auto hits = launcher.search(u" CODE "_s);
        QCOMPARE(hits.size(), 2);
        const QVariantMap expected{{u"name"_s, u"Code"_s}, {u"path"_s, u"Code.lnk"_s},
                                   {u"desc"_s, u"Tools"_s}, {u"icon"_s, u"icon.png"_s}};
        QCOMPARE(hits.first().toMap(), expected);

        AppPlugin plugin(&launcher);
        PluginQueryRequest request;
        request.id = 17;
        request.invocation.arguments = u"code"_s;
        request.limit = 1;
        const auto reply = plugin.query(request);
        QCOMPARE(reply.id, request.id);
        QCOMPARE(reply.items.size(), 1);
        QVariantMap item = reply.items.first().toMap();
        const QVariantMap action{{u"type"_s, u"launch"_s}, {u"data"_s, u"Code.lnk"_s}, {u"plugin"_s, u"app"_s}};
        QCOMPARE(item.take(u"action"_s).toMap(), action);
        QCOMPARE(item, expected);
        QCOMPARE(plugin.query(u"code"_s).size(), 2);
    }

    // 设置 TYPEGO_BENCH 后记录预热一次、重复 11 次的中位数，避免在 CI 上断言耗时。
    void benchmark()
    {
        if (!qEnvironmentVariableIsSet("TYPEGO_BENCH")) QSKIP("Optional benchmark");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QStringList names = {u"Visual Studio Code"_s, u"计算器"_s, u"Microsoft Edge"_s,
            u"记事本"_s, u"QQ音乐"_s, u"Google Chrome"_s, u"Notepad++"_s, u"微信开发者工具"_s,
            u"Windows Terminal"_s, u"PowerShell"_s, u"文件管理器"_s, u"Adobe Acrobat Reader"_s};
        const QStringList queries = {u"c"_s, u"co"_s, u"cod"_s, u"code"_s, u"j"_s, u"js"_s, u"jsq"_s,
            u"wei"_s, u"微信"_s, u"zhong"_s, u"microsoft"_s, u"studio"_s, u"xyz"_s};
        QList<AppItem> apps;
        for (int i = 0; i < 6000; ++i) {
            const QString name = names.at(i % names.size()) + u" "_s + QString::number(i);
            apps.append(AppItem{{name, u"C:/Programs/"_s + name + u".lnk"_s, u"Start Menu / Apps"_s, {}}, {}});
        }
        for (AppItem &app : apps) app.match = AppMatcher::buildEntry(app.name, app.path, app.desc);
        AppLauncher launcher(nullptr, dir.path(), apps);
        const auto measure = [](const char *label, auto run) {
            QList<qint64> samples;
            int check = 0;
            for (int i = 0; i < 12; ++i) {
                QElapsedTimer timer;
                timer.start();
                check = run();
                if (i) samples.append(timer.nsecsElapsed());
            }
            std::sort(samples.begin(), samples.end());
            qInfo() << label << samples.at(5) / 1e6 << "ms" << check;
        };
        measure("build", [&] {
            int sum = 0;
            for (const auto &app : std::as_const(apps))
                sum += AppMatcher::buildEntry(app.name, app.path, app.desc).pinyin.full.size();
            return sum;
        });
        measure("match", [&] {
            int sum = 0;
            for (const auto &query : queries) {
                const AppMatcher::Query matcher(query);
                for (const auto &app : std::as_const(apps))
                    sum += matcher.evaluate(app.match).score;
            }
            return sum;
        });
        measure("search", [&] {
            int sum = 0;
            for (const auto &query : queries) sum += launcher.search(query).size();
            return sum;
        });
        measure("empty", [&] { return launcher.search({}).size(); });
    }
};

QTEST_GUILESS_MAIN(TstAppSearch)
#include "tst_app_search.moc"
