#pragma once

#include "plugins/PluginDescriptor.h"

#include <QObject>
#include <QPointer>
#include <QWidget>
#include <functional>

class IPlugin;
class PluginManager;
class QStackedWidget;
class QVBoxLayout;

// 启动器承载宿主：所有功能界面都挂在启动器窗口内，功能不再各自开顶层窗口。
// - 承载区分两层：功能页面和该功能自己的设置子页，切换功能时复用同一块区域。
// - 离开功能前先经过 prepareToLeave 保存检查，被拒绝时界面留在原地。
// - 覆盖层（如截屏）例外：它必须全屏接管，插件拿到的是顶层窗口本身。
class AppHost final : public QObject {
    Q_OBJECT
public:
    explicit AppHost(PluginManager *manager, QObject *parent = nullptr);
    ~AppHost() override;

    // 承载区容器：启动器把它放进自己的堆叠页面。
    QWidget *container() const { return m_container.data(); }

    // 在承载区打开功能界面；覆盖层走独立全屏窗口，不占用承载区。
    bool open(const PluginInvocation &invocation);
    bool open(const QString &command, const QString &args = {});

    // 当前承载的功能命令，空表示承载区空闲。
    QString hostedCommand() const { return m_command; }
    QString hostedPluginId() const { return m_pluginId; }
    // 当前承载的界面，截图与测试直接取，不靠 objectName 猜。
    QWidget *hostedView() const { return m_view; }
    // 当前功能是否提供自己的设置页。
    bool hostedHasSettings() const;
    // 设置子页是否打开。
    bool settingsOpen() const { return m_settingsView != nullptr; }

    // 退回上一层：设置子页 -> 功能界面 -> 空。离开检查不通过时留在原地。
    void requestBack(PluginLeaveReason reason = PluginLeaveReason::Navigate,
                     std::function<void(bool)> completed = {});
    // 关闭全部承载内容，用于退出前的统一保存检查。
    void requestCloseAll(PluginLeaveReason reason, std::function<void(bool)> completed = {});
    // 功能被禁用或界面失效时丢弃承载内容。
    void discard(const QString &pluginId);

    // 功能自己的设置界面：作为承载区的子页打开，不另开顶层窗口。
    bool openSettings(const QString &pluginId);

signals:
    // 承载区内容变化：启动器据此切换搜索页与承载页，并调整标题栏。
    void hostedChanged();
    void operationFailed();

private:
    void showPlugin(const PluginInvocation &invocation);
    bool openOverlay(const PluginInvocation &invocation);
    // 摘下当前功能界面并释放资源，承载区回到空闲状态。
    void releaseView();
    void closeSettings();
    void closeOverlay();
    void leaveHosted(PluginLeaveReason reason, std::function<void(bool)> completed);

    PluginManager *m_manager;
    QPointer<QWidget> m_container;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_appPage = nullptr;
    QWidget *m_settingsPage = nullptr;
    QVBoxLayout *m_appLayout = nullptr;
    QVBoxLayout *m_settingsLayout = nullptr;
    QPointer<QWidget> m_view;
    QPointer<QWidget> m_settingsView;
    QPointer<QWidget> m_overlayWindow;
    // 刚释放、尚未销毁的界面：插件再交回同一个界面时说明它已不可用。
    QPointer<QWidget> m_releasedView;
    QString m_command;
    QString m_pluginId;
    QString m_settingsPluginId;
    QString m_overlayPluginId;
    bool m_leaving = false;
};
