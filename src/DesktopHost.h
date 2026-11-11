#pragma once

#include "plugins/PluginDescriptor.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <functional>

class IPlugin;
class PluginManager;
class Settings;
class ThemeManager;
class QWidget;

// 独立应用宿主：每个功能都是一个顶层窗口，和启动器并列，不再承载在启动器结果页里。
// - 窗口按需求创建，插件实例仍由 PluginManager 懒加载。
// - 关闭窗口先经过 prepareToLeave（保存检查），拒绝时窗口保持打开。
// - 窗口几何按命令关键字持久化；副屏拔插后由 ScreenPosition 拉回可见区域。
class DesktopHost final : public QObject {
    Q_OBJECT
public:
    DesktopHost(PluginManager *manager, Settings *settings, ThemeManager *themeManager,
                QObject *parent = nullptr);
    ~DesktopHost() override;

    // 打开（必要时创建）应用的独立窗口并激活。失败返回 false，由调用方提示。
    bool open(const PluginInvocation &invocation);
    bool open(const QString &command, const QString &args = {});
    // 关闭窗口：key 可以是命令关键字或插件 ID，accepted 为 true 表示离开检查通过且窗口已收起。
    void requestClose(const QString &key, PluginLeaveReason reason = PluginLeaveReason::Navigate,
                      std::function<void(bool)> completed = {});
    // 关闭全部窗口，用于退出前的统一保存检查。
    void requestCloseAll(PluginLeaveReason reason, std::function<void(bool)> completed = {});
    // 应用被禁用或视图失效时丢弃窗口与界面。
    void discard(const QString &pluginId);
    bool hasWindow(const QString &key) const;
    int windowCount() const;
    // 取具体应用窗口，供截图与测试使用，避免按 objectName 猜。
    QWidget *windowFor(const QString &key) const;
    // 应用自己的设置界面：有设置页的插件从标题栏齿轮按钮打开，已有窗口时只前置。
    bool openSettings(const QString &key);

signals:
    // 应用窗口被打开：启动器据此收起自己，应用不再挂在启动器下面。
    void appOpened(const QString &command);
    void appClosed(const QString &command);
    // 应用设置窗口关闭，供截图与测试观察生命周期。
    void settingsClosed(const QString &pluginId);
    // 应用窗口里的「启动器」按钮：请求显示启动器。
    void launcherRequested();
    void operationFailed();

private:
    class AppWindow;
    class SettingsWindow;
    AppWindow *createWindow(const PluginInvocation &invocation, const PluginCommand &command);
    void closeWindow(const QString &pluginId, AppWindow *window);
    QString resolvePluginId(const QString &key) const;

    PluginManager *m_manager;
    Settings *m_settings;
    ThemeManager *m_themeManager;
    QHash<QString, QPointer<AppWindow>> m_windows;
    // 设置窗口按插件 ID 单独缓存，与主界面窗口互不影响。
    QHash<QString, QPointer<SettingsWindow>> m_settingsWindows;
};
