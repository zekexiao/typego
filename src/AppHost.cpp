#include "AppHost.h"

#include "plugins/IPlugin.h"
#include "plugins/PluginManager.h"

#include <QIcon>
#include <QMetaObject>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

AppHost::AppHost(PluginManager *manager, QObject *parent)
    : QObject(parent)
    , m_manager(manager)
{
    m_container = new QWidget(nullptr, Qt::Widget);
    m_container->setObjectName(QStringLiteral("appHostArea"));
    auto *layout = new QVBoxLayout(m_container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // 承载区只有两层：功能页面和它的设置子页。切换功能时复用同一块区域，
    // 不为每个功能各开一个顶层窗口，启动器始终只有一个主窗口。
    m_stack = new QStackedWidget(m_container);
    m_appPage = new QWidget(m_stack);
    m_settingsPage = new QWidget(m_stack);
    m_appLayout = new QVBoxLayout(m_appPage);
    m_appLayout->setContentsMargins(0, 0, 0, 0);
    m_appLayout->setSpacing(0);
    m_settingsLayout = new QVBoxLayout(m_settingsPage);
    m_settingsLayout->setContentsMargins(0, 0, 0, 0);
    m_settingsLayout->setSpacing(0);
    m_stack->addWidget(m_appPage);
    m_stack->addWidget(m_settingsPage);
    layout->addWidget(m_stack);

    connect(manager, &PluginManager::pluginDisabled, this, &AppHost::discard);
    // 插件自己请求关闭界面（保存完成、取消截屏等）走与返回键相同的离开检查。
    connect(manager, &PluginManager::pluginCreated, this, [this](const QString &id, IPlugin *plugin) {
        connect(plugin, &IPlugin::viewCloseRequested, this, [this, id]() {
            if (m_overlayWindow && m_overlayPluginId == id) {
                closeOverlay();
                return;
            }
            if (m_pluginId == id) requestBack();
        });
    });
    // 设置页和标题栏齿轮共用同一个打开入口。
    manager->setSettingsOpener([this](const QString &pluginId) { return openSettings(pluginId); });
}

AppHost::~AppHost()
{
    // 打开器捕获了 this，析构前必须解除，否则设置页会在已销毁的宿主上回调。
    m_manager->setSettingsOpener({});
    if (m_overlayWindow) {
        m_overlayWindow->hide();
        delete m_overlayWindow.data();
        m_overlayWindow = nullptr;
    }
    // 容器被启动器放进堆叠页面时随启动器一起销毁；没人接手时由宿主兜底。
    if (m_container) delete m_container.data();
    m_container = nullptr;
    m_stack = nullptr;
    m_appPage = nullptr;
    m_settingsPage = nullptr;
    m_appLayout = nullptr;
    m_settingsLayout = nullptr;
}

bool AppHost::open(const QString &command, const QString &args)
{
    return open(m_manager->invocation(command, args));
}

bool AppHost::open(const PluginInvocation &invocation)
{
    const PluginCommand *descriptor = m_manager->commandDescriptor(invocation.keyword);
    if (!descriptor || !m_manager->isEnabled(invocation.keyword)) return false;
    if (descriptor->presentation == PluginPresentation::Overlay) return openOverlay(invocation);

    IPlugin *plugin = m_manager->plugin(invocation.keyword);
    if (!plugin) return false;

    // 同一功能已经在承载区里：只切换命令，界面留在原地。
    if (!m_command.isEmpty() && m_pluginId == invocation.pluginId) {
        plugin->activate(invocation);
        m_command = invocation.keyword;
        closeSettings();
        m_stack->setCurrentWidget(m_appPage);
        emit hostedChanged();
        return true;
    }

    // 换功能前先离开当前功能：保存检查不通过就留在原地，不做无谓切换。
    if (!m_command.isEmpty() || !m_view.isNull()) {
        if (m_leaving) return false;
        m_leaving = true;
        QPointer<AppHost> guard(this);
        m_manager->requestLeave(m_command, PluginLeaveReason::Navigate,
            [guard, invocation](bool accepted) {
                if (!guard) return;
                guard->m_leaving = false;
                if (!accepted) {
                    emit guard->operationFailed();
                    return;
                }
                guard->releaseView();
                guard->showPlugin(invocation);
            });
        return true;
    }

    showPlugin(invocation);
    return true;
}

void AppHost::showPlugin(const PluginInvocation &invocation)
{
    IPlugin *plugin = m_manager->plugin(invocation.keyword);
    if (!plugin) {
        emit operationFailed();
        return;
    }
    plugin->activate(invocation);
    // 界面必须直接挂在功能页面上，插件创建界面时用的父对象要和这里一致。
    QWidget *view = plugin->createView(m_appPage);
    if (!view) {
        emit operationFailed();
        return;
    }
    if (view == m_releasedView) {
        // 插件交回的是刚释放、还没销毁的界面：等它销毁完再重新创建。
        QMetaObject::invokeMethod(this, [this, invocation]() { showPlugin(invocation); },
                                  Qt::QueuedConnection);
        return;
    }
    m_releasedView = nullptr;
    m_view = view;
    m_command = invocation.keyword;
    m_pluginId = invocation.pluginId;
    m_appLayout->addWidget(view);
    m_stack->setCurrentWidget(m_appPage);
    emit hostedChanged();
}

bool AppHost::openOverlay(const PluginInvocation &invocation)
{
    IPlugin *plugin = m_manager->plugin(invocation.keyword);
    if (!plugin) return false;
    plugin->activate(invocation);

    // 覆盖层必须全屏接管，插件拿到的是顶层窗口本身，由它决定透明和焦点。
    auto *window = new QWidget(nullptr, Qt::Window);
    window->setObjectName(QStringLiteral("pluginOverlayWindow"));
    window->setWindowIcon(QIcon(QStringLiteral(":/assets/icon.png")));
    QWidget *view = plugin->createView(window);
    if (!view) {
        delete window;
        return false;
    }
    m_overlayWindow = window;
    m_overlayPluginId = invocation.pluginId;
    window->showFullScreen();
    return true;
}

void AppHost::releaseView()
{
    const QString command = m_command;
    m_command.clear();
    m_pluginId.clear();
    QWidget *view = m_view.data();
    m_view = nullptr;
    if (view) view->hide();
    // 先让插件停手并释放资源：插件可能还持有界面指针。
    if (!command.isEmpty()) {
        if (IPlugin *plugin = m_manager->plugin(command)) {
            plugin->deactivate();
            plugin->releaseInactiveResources();
        }
    }
    if (view) {
        m_appLayout->removeWidget(view);
        m_releasedView = view;
        view->deleteLater();
    }
}

void AppHost::closeSettings()
{
    if (!m_settingsView) return;
    QWidget *view = m_settingsView.data();
    m_settingsView = nullptr;
    m_settingsPluginId.clear();
    m_settingsLayout->removeWidget(view);
    view->deleteLater();
    m_stack->setCurrentWidget(m_appPage);
    emit hostedChanged();
}

void AppHost::closeOverlay()
{
    if (!m_overlayWindow) return;
    QWidget *window = m_overlayWindow.data();
    m_overlayWindow = nullptr;
    m_overlayPluginId.clear();
    window->hide();
    window->deleteLater();
}

void AppHost::requestBack(PluginLeaveReason reason, std::function<void(bool)> completed)
{
    // 设置子页先退：设置即时生效，不需要保存检查。
    if (m_settingsView) {
        closeSettings();
        if (completed) completed(true);
        return;
    }
    if (m_command.isEmpty() && m_view.isNull()) {
        if (completed) completed(true);
        return;
    }
    leaveHosted(reason, std::move(completed));
}

void AppHost::leaveHosted(PluginLeaveReason reason, std::function<void(bool)> completed)
{
    if (m_leaving) {
        if (completed) completed(false);
        return;
    }
    const QString command = m_command;
    m_leaving = true;
    QPointer<AppHost> guard(this);
    m_manager->requestLeave(command, reason,
        [guard, completed = std::move(completed)](bool accepted) {
            if (!guard) return;
            guard->m_leaving = false;
            if (!accepted) {
                emit guard->operationFailed();
                if (completed) completed(false);
                return;
            }
            guard->releaseView();
            emit guard->hostedChanged();
            if (completed) completed(true);
        });
}

void AppHost::requestCloseAll(PluginLeaveReason reason, std::function<void(bool)> completed)
{
    closeSettings();
    if (m_command.isEmpty() && m_view.isNull()) {
        closeOverlay();
        if (completed) completed(true);
        return;
    }
    leaveHosted(reason, std::move(completed));
}

void AppHost::discard(const QString &pluginId)
{
    if (m_overlayWindow && m_overlayPluginId == pluginId) closeOverlay();
    if (m_settingsView && m_settingsPluginId == pluginId) closeSettings();
    if (m_pluginId == pluginId) {
        releaseView();
        emit hostedChanged();
    }
}

bool AppHost::openSettings(const QString &pluginId)
{
    if (!m_manager->hasSettings(pluginId)) return false;
    const PluginDescriptor *descriptor = m_manager->descriptor(pluginId);
    if (!descriptor || descriptor->commands.isEmpty()) return false;
    if (m_settingsView) closeSettings();

    QWidget *settings = m_manager->settingsWidgetForCommand(descriptor->commands.first().keyword);
    if (!settings) return false;
    // 设置页由插件创建时不带父对象，这里挂到承载区的设置子页上。
    settings->setParent(m_settingsPage);
    m_settingsView = settings;
    m_settingsPluginId = pluginId;
    m_settingsLayout->addWidget(settings);
    m_stack->setCurrentWidget(m_settingsPage);
    emit hostedChanged();
    return true;
}

bool AppHost::hostedHasSettings() const
{
    return !m_pluginId.isEmpty() && m_manager->hasSettings(m_pluginId);
}
