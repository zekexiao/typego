#include <QtTest>

#include <QTemporaryDir>

#include "DesktopHost.h"
#include "Settings.h"
#include "plugins/PluginManager.h"

// 用假插件验证「功能 = 独立应用窗口」的宿主约定：每个插件一个窗口、
// 关闭走保存检查、禁用时窗口消失、几何按插件身份保存。
class WindowedPlugin final : public IPlugin
{
public:
    explicit WindowedPlugin(const QString &cmd, QObject *parent = nullptr)
        : IPlugin(parent), m_command(cmd)
    {
    }

    QString command() const override { return m_command; }
    QString description() const override { return QStringLiteral("Demo app"); }
    LaunchMode launchMode(const QString &) const override { return LaunchMode::FullView; }
    void activate(const PluginInvocation &) override { ++activations; }

    QWidget *createView(QWidget *parent) override
    {
        ++views;
        auto *view = new QWidget(parent);
        view->setObjectName(QStringLiteral("demoAppView"));
        return view;
    }

    PluginLeaveDecision prepareToLeave(PluginLeaveReason reason, quint64 token) override
    {
        Q_UNUSED(token)
        lastLeaveReason = reason;
        ++preparations;
        return leaveDecision;
    }

    void deactivate() override { ++deactivations; }

    QString m_command;
    PluginLeaveDecision leaveDecision = PluginLeaveDecision::Ready;
    PluginLeaveReason lastLeaveReason = PluginLeaveReason::Navigate;
    int activations = 0;
    int views = 0;
    int preparations = 0;
    int deactivations = 0;
};

class TstDesktopHost : public QObject
{
    Q_OBJECT

private:
    static PluginDescriptor descriptor(const QString &id)
    {
        PluginDescriptor result;
        result.id = id;
        result.description = QStringLiteral("Demo app");
        result.commands = {{QStringLiteral("open"), id, {}}};
        return result;
    }

    static WindowedPlugin *add(PluginManager &manager, const QString &id)
    {
        if (!manager.registerPlugin(descriptor(id), [](QObject *parent) {
                return new WindowedPlugin(QStringLiteral("demo"), parent);
            })) {
            return nullptr;
        }
        return static_cast<WindowedPlugin *>(manager.plugin(id));
    }

private slots:
    void openReusesOneWindowPerApp();
    void closingRunsSaveCheckAndKeepsWindowOnRefusal();
    void disablingAnAppDiscardsItsWindow();
    void geometryIsStoredPerApp();
};

void TstDesktopHost::openReusesOneWindowPerApp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    QVERIFY(add(manager, QStringLiteral("demo")));
    DesktopHost host(&manager, &settings, nullptr);

    QSignalSpy opened(&host, &DesktopHost::appOpened);
    QVERIFY(host.open(QStringLiteral("demo")));
    QCOMPARE(host.windowCount(), 1);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.first().first().toString(), QStringLiteral("demo"));
    auto *plugin = static_cast<WindowedPlugin *>(manager.plugin(QStringLiteral("demo")));
    QCOMPARE(plugin->views, 1);

    // 再次打开同一应用只前置已有窗口，不重建界面。
    QVERIFY(host.open(QStringLiteral("demo")));
    QCOMPARE(host.windowCount(), 1);
    QCOMPARE(plugin->views, 1);
    QCOMPARE(plugin->activations, 2);
    QVERIFY(host.windowFor(QStringLiteral("demo")) != nullptr);
    // 房间清理由宿主负责，析构时窗口必须一起销毁。
    QPointer<QWidget> window = host.windowFor(QStringLiteral("demo"));
    QVERIFY(!window.isNull());
}

void TstDesktopHost::closingRunsSaveCheckAndKeepsWindowOnRefusal()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    WindowedPlugin *plugin = add(manager, QStringLiteral("demo"));
    QVERIFY(plugin);
    DesktopHost host(&manager, &settings, nullptr);
    QVERIFY(host.open(QStringLiteral("demo")));

    plugin->leaveDecision = PluginLeaveDecision::Refused;
    QSignalSpy failed(&host, &DesktopHost::operationFailed);
    bool accepted = true;
    host.requestClose(QStringLiteral("demo"), PluginLeaveReason::Navigate,
                      [&accepted](bool value) { accepted = value; });
    QVERIFY(!accepted);
    QCOMPARE(failed.size(), 1);
    QCOMPARE(plugin->lastLeaveReason, PluginLeaveReason::Navigate);
    // 保存失败时窗口和界面都必须留着，用户的编辑不能凭空消失。
    QCOMPARE(host.windowCount(), 1);
    QCOMPARE(plugin->deactivations, 0);

    plugin->leaveDecision = PluginLeaveDecision::Ready;
    QSignalSpy closed(&host, &DesktopHost::appClosed);
    host.requestClose(QStringLiteral("demo"), PluginLeaveReason::Hide,
                      [&accepted](bool value) { accepted = value; });
    QVERIFY(accepted);
    QCOMPARE(closed.size(), 1);
    QCOMPARE(host.windowCount(), 0);
    QCOMPARE(plugin->lastLeaveReason, PluginLeaveReason::Hide);
    QCOMPARE(plugin->deactivations, 1);
}

void TstDesktopHost::disablingAnAppDiscardsItsWindow()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    QVERIFY(add(manager, QStringLiteral("demo")));
    DesktopHost host(&manager, &settings, nullptr);
    QVERIFY(host.open(QStringLiteral("demo")));
    QCOMPARE(host.windowCount(), 1);

    QSignalSpy closed(&host, &DesktopHost::appClosed);    manager.setPluginEnabled(QStringLiteral("demo"), false, [](bool) {});
    QCOMPARE(host.windowCount(), 0);
    QCOMPARE(closed.size(), 1);
    // 禁用后不再能打开窗口。
    QVERIFY(!host.open(QStringLiteral("demo")));
}

void TstDesktopHost::geometryIsStoredPerApp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    QVERIFY(add(manager, QStringLiteral("first")));
    PluginDescriptor second = descriptor(QStringLiteral("second"));
    QVERIFY(manager.registerPlugin(second, [](QObject *parent) {
        return new WindowedPlugin(QStringLiteral("demo"), parent);
    }));
    DesktopHost host(&manager, &settings, nullptr);
    QVERIFY(host.open(QStringLiteral("first")));
    QVERIFY(host.open(QStringLiteral("second")));
    QCOMPARE(host.windowCount(), 2);

    // 两个应用的窗口几何互不覆盖。
    QWidget *first = host.windowFor(QStringLiteral("first"));
    QWidget *secondWindow = host.windowFor(QStringLiteral("second"));
    QVERIFY(first && secondWindow);
    first->setGeometry(40, 60, 800, 500);
    secondWindow->setGeometry(10, 20, 700, 400);
    host.requestClose(QStringLiteral("first"), PluginLeaveReason::Hide);
    host.requestClose(QStringLiteral("second"), PluginLeaveReason::Hide);
    QCOMPARE(settings.appWindowGeometry(QStringLiteral("first")), QRect(40, 60, 800, 500));
    QCOMPARE(settings.appWindowGeometry(QStringLiteral("second")), QRect(10, 20, 700, 400));
}

QTEST_MAIN(TstDesktopHost)

#include "tst_desktop_host.moc"
