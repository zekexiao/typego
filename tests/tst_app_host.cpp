#include <QtTest>

#include <QStackedWidget>
#include <QTemporaryDir>

#include "AppHost.h"
#include "Settings.h"
#include "plugins/PluginManager.h"

// 用假插件验证「启动器承载功能」的宿主约定：界面挂在承载区容器里，
// 返回走保存检查、禁用时界面消失、设置是浮在承载区上的模态弹窗。
class HostedPlugin final : public IPlugin
{
public:
    explicit HostedPlugin(const QString &cmd, QObject *parent = nullptr)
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

    QWidget *settingsWidget() override
    {
        ++settingsViews;
        auto *widget = new QWidget;
        widget->setObjectName(QStringLiteral("demoSettingsView"));
        return widget;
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
    int settingsViews = 0;
    int preparations = 0;
    int deactivations = 0;
};

class TstAppHost : public QObject
{
    Q_OBJECT

private:
    static PluginDescriptor descriptor(const QString &id, bool settings = false)
    {
        PluginDescriptor result;
        result.id = id;
        result.description = QStringLiteral("Demo app");
        result.hasSettings = settings;
        result.commands = {{QStringLiteral("open"), id, {}}};
        return result;
    }

    static HostedPlugin *add(PluginManager &manager, const QString &id, bool settings = false)
    {
        if (!manager.registerPlugin(descriptor(id, settings), [id](QObject *parent) {
                return new HostedPlugin(id, parent);
            })) {
            return nullptr;
        }
        return static_cast<HostedPlugin *>(manager.plugin(id));
    }

private:
    // 启动器窗口里的承载页面：和真实结构一致，界面挂在承载区而不是新的顶层窗口。
    static QWidget *attachToLauncher(AppHost &host)
    {
        auto *launcher = new QWidget;
        auto *stack = new QStackedWidget(launcher);
        stack->addWidget(host.container());
        return launcher;
    }

private slots:
    void openHostsViewInsideLauncher();
    void backRunsSaveCheckAndKeepsViewOnRefusal();
    void disablingAnAppDiscardsItsView();
    void settingsOpenAsModalDialog();
    void switchingAppLeavesThePreviousOne();
};

void TstAppHost::openHostsViewInsideLauncher()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    QVERIFY(add(manager, QStringLiteral("demo")));
    AppHost host(&manager);
    QWidget *launcher = attachToLauncher(host);

    QSignalSpy changed(&host, &AppHost::hostedChanged);
    QVERIFY(host.open(QStringLiteral("demo")));
    QCOMPARE(host.hostedCommand(), QStringLiteral("demo"));
    QVERIFY(host.hostedView() != nullptr);
    // 界面挂在承载区容器里，不是另开的顶层窗口。
    QVERIFY(host.container()->isAncestorOf(host.hostedView()));
    QVERIFY(!host.container()->isWindow());
    QVERIFY(!host.hostedView()->isWindow());
    QCOMPARE(changed.size(), 1);

    auto *plugin = static_cast<HostedPlugin *>(manager.plugin(QStringLiteral("demo")));
    QCOMPARE(plugin->views, 1);
    QCOMPARE(plugin->activations, 1);

    // 再次打开同一功能只切换命令，界面留在原地，不重建。
    QVERIFY(host.open(QStringLiteral("demo")));
    QCOMPARE(plugin->views, 1);
    QCOMPARE(plugin->activations, 2);
    QVERIFY(host.hostedView() != nullptr);
    delete launcher;
}

void TstAppHost::backRunsSaveCheckAndKeepsViewOnRefusal()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    HostedPlugin *plugin = add(manager, QStringLiteral("demo"));
    QVERIFY(plugin);
    AppHost host(&manager);
    QVERIFY(host.open(QStringLiteral("demo")));

    plugin->leaveDecision = PluginLeaveDecision::Refused;
    QSignalSpy failed(&host, &AppHost::operationFailed);
    bool accepted = true;
    host.requestBack(PluginLeaveReason::Navigate, [&accepted](bool value) { accepted = value; });
    QVERIFY(!accepted);
    QCOMPARE(failed.size(), 1);
    QCOMPARE(plugin->lastLeaveReason, PluginLeaveReason::Navigate);
    // 保存失败时界面必须留着，用户的编辑不能凭空消失。
    QVERIFY(host.hostedView() != nullptr);
    QCOMPARE(plugin->deactivations, 0);

    plugin->leaveDecision = PluginLeaveDecision::Ready;
    host.requestBack(PluginLeaveReason::Hide, [&accepted](bool value) { accepted = value; });
    QVERIFY(accepted);
    QVERIFY(host.hostedView() == nullptr);
    QVERIFY(host.hostedCommand().isEmpty());
    QCOMPARE(plugin->lastLeaveReason, PluginLeaveReason::Hide);
    QCOMPARE(plugin->deactivations, 1);
}

void TstAppHost::disablingAnAppDiscardsItsView()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    QVERIFY(add(manager, QStringLiteral("demo")));
    AppHost host(&manager);
    QVERIFY(host.open(QStringLiteral("demo")));
    QVERIFY(host.hostedView() != nullptr);

    manager.setPluginEnabled(QStringLiteral("demo"), false, [](bool) {});
    QVERIFY(host.hostedView() == nullptr);
    QVERIFY(host.hostedCommand().isEmpty());
    // 禁用后不再能承载这个功能。
    QVERIFY(!host.open(QStringLiteral("demo")));
}

void TstAppHost::settingsOpenAsModalDialog()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    HostedPlugin *plugin = add(manager, QStringLiteral("demo"), true);
    QVERIFY(plugin);
    AppHost host(&manager);
    QWidget *launcher = attachToLauncher(host);
    QVERIFY(host.open(QStringLiteral("demo")));

    QVERIFY(host.openSettings(QStringLiteral("demo")));
    QVERIFY(host.settingsOpen());
    QCOMPARE(plugin->settingsViews, 1);
    // 设置是浮在承载区上的模态弹窗，功能界面原地保留，不被替换掉。
    QVERIFY(host.hostedView() != nullptr);
    QVERIFY(!host.container()->isWindow());

    // 关闭设置弹窗后功能界面还在原处。
    host.requestBack();
    QVERIFY(!host.settingsOpen());
    QVERIFY(host.hostedView() != nullptr);
    // 再返回才回到搜索结果页。
    host.requestBack();
    QVERIFY(host.hostedView() == nullptr);
    QVERIFY(host.hostedCommand().isEmpty());
    delete launcher;
}

void TstAppHost::switchingAppLeavesThePreviousOne()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Settings settings(dir.filePath(QStringLiteral("settings.ini")));
    PluginManager manager;
    manager.setSettings(&settings);
    HostedPlugin *first = add(manager, QStringLiteral("first"));
    HostedPlugin *second = add(manager, QStringLiteral("second"));
    QVERIFY(first && second);
    AppHost host(&manager);

    QVERIFY(host.open(QStringLiteral("first")));
    QVERIFY(host.open(QStringLiteral("second")));
    QCOMPARE(host.hostedCommand(), QStringLiteral("second"));
    QCOMPARE(host.hostedPluginId(), QStringLiteral("second"));
    // 换功能时上一个功能先走离开检查并释放资源。
    QCOMPARE(first->lastLeaveReason, PluginLeaveReason::Navigate);
    QCOMPARE(first->deactivations, 1);
    QCOMPARE(second->deactivations, 0);
}

QTEST_MAIN(TstAppHost)

#include "tst_app_host.moc"
