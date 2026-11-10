#include "DesktopHost.h"

#include "Settings.h"
#include "ThemeManager.h"
#include "TitleBarButton.h"
#include "plugins/IPlugin.h"
#include "plugins/PluginManager.h"
#include "utils/ScreenPosition.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <QWKWidgets/widgetwindowagent.h>

namespace {
constexpr QSize DefaultAppWindowSize(960, 640);

// 主屏优先的屏幕列表，供窗口几何恢复做就近判断。
QList<QRect> availableScreens()
{
    QList<QRect> screens;
    if (QScreen *primary = QGuiApplication::primaryScreen()) screens.append(primary->availableGeometry());
    for (QScreen *screen : QGuiApplication::screens()) {
        if (screen != QGuiApplication::primaryScreen()) screens.append(screen->availableGeometry());
    }
    return screens;
}
} // namespace

// 独立应用窗口：无边框标题栏 + 应用界面。标题栏只放应用名、启动器入口和关闭，
// 这里没有「分离/嵌回」，因为应用本身就是顶层窗口。
// 覆盖层（截屏）不画标题栏，由插件自己决定透明、全屏和焦点。
class DesktopHost::AppWindow final : public QWidget {
public:
    AppWindow(DesktopHost *host, const PluginInvocation &invocation, const QString &title,
              bool overlay, ThemeManager *themeManager, Settings *settings)
        : QWidget(nullptr)
        , m_host(host)
        , m_command(invocation.keyword)
        , m_pluginId(invocation.pluginId)
        , m_settings(settings)
        , m_overlay(overlay)
    {
        setObjectName(overlay ? QStringLiteral("pluginOverlayWindow") : QStringLiteral("appWindow"));
        setWindowTitle(title);
        setWindowIcon(QIcon(QStringLiteral(":/assets/icon.png")));
        if (overlay) return;

        setAttribute(Qt::WA_DontCreateNativeAncestors);
        setMinimumSize(560, 360);
        // 顶层窗口只画一层底色，应用窗口沿用主程序同一套材质与配色。
        setProperty("useWindowMaterial", true);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *agent = new QWK::WidgetWindowAgent(this);
        agent->setup(this);

        auto *titleBar = new QWidget(this);
        titleBar->setObjectName(QStringLiteral("windowTitleBar"));
        titleBar->setFixedHeight(36);
        auto *titleLayout = new QHBoxLayout(titleBar);
        titleLayout->setContentsMargins(12, 0, 4, 0);
        titleLayout->setSpacing(4);
        auto *titleLabel = new QLabel(windowTitle(), titleBar);
        titleLabel->setObjectName(QStringLiteral("windowTitle"));
        connect(this, &QWidget::windowTitleChanged, titleLabel, &QLabel::setText);
        titleLayout->addWidget(titleLabel);
        titleLayout->addStretch();
        // 标题栏文案用显式上下文：AppWindow 是内部类且没有 Q_OBJECT，tr() 会落到 QWidget 上。
        auto *launcherButton = new QPushButton(
            QCoreApplication::translate("DesktopHost", "Launcher"), titleBar);
        launcherButton->setObjectName(QStringLiteral("titleEmbedButton"));
        launcherButton->setCursor(Qt::PointingHandCursor);
        launcherButton->setToolTip(QCoreApplication::translate("DesktopHost", "Go to the launcher"));
        launcherButton->setAccessibleName(QCoreApplication::translate("DesktopHost", "Go to the launcher"));
        titleLayout->addWidget(launcherButton);
        auto *closeButton = new TitleBarIconButton(TitleBarIconButton::Glyph::Close, themeManager, titleBar);
        closeButton->setObjectName(QStringLiteral("windowCloseButton"));
        closeButton->setToolTip(QCoreApplication::translate("DesktopHost", "Close"));
        closeButton->setAccessibleName(QCoreApplication::translate("DesktopHost", "Close"));
        titleLayout->addWidget(closeButton);

        auto *content = new QWidget(this);
        content->setObjectName(QStringLiteral("appContent"));
        m_contentLayout = new QVBoxLayout(content);
        m_contentLayout->setContentsMargins(0, 0, 0, 0);
        m_contentLayout->setSpacing(0);

        layout->addWidget(titleBar);
        layout->addWidget(content, 1);

        agent->setTitleBar(titleBar);
        agent->setSystemButton(QWK::WindowAgentBase::Close, closeButton);
        agent->setHitTestVisible(launcherButton, true);
        agent->setHitTestVisible(closeButton, true);
        connect(closeButton, &QPushButton::clicked, this, [this]() { m_host->requestClose(m_pluginId); });
        connect(launcherButton, &QPushButton::clicked, this, [this]() { emit m_host->launcherRequested(); });
    }

    // 插件界面挂在这里：普通应用是内容区，覆盖层直接是顶层窗口（插件要改窗口属性）。
    QWidget *contentParent() { return m_overlay ? this : m_contentLayout->parentWidget(); }

    void setView(QWidget *view)
    {
        if (!view || m_overlay) return;
        m_contentLayout->addWidget(view);
    }

    void showApp(const QString &command)
    {
        m_command = command;
        if (!m_overlay) {
            // 几何按插件身份保存：同一应用的不同命令（如设置页各分节）共用一个窗口。
            const QRect geometry = ScreenPosition::restoreRect(m_settings->appWindowGeometry(m_pluginId),
                m_settings->hasAppWindowGeometry(m_pluginId), DefaultAppWindowSize, availableScreens());
            setGeometry(geometry);
            show();
        } else {
            showFullScreen();
        }
        raise();
        activateWindow();
    }

    QString command() const { return m_command; }
    QString pluginId() const { return m_pluginId; }
    bool closing() const { return m_closing; }
    void setClosing(bool closing) { m_closing = closing; }

    // 几何只在窗口真正收起时写一次，避免每次显示都落盘。
    void saveGeometryIfNeeded()
    {
        if (m_overlay || !isVisible()) return;
        m_settings->setAppWindowGeometry(m_pluginId, geometry());
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        // 关闭按钮和 Alt+F4 走同一条离开检查，保存失败时窗口保持打开。
        event->ignore();
        m_host->requestClose(m_pluginId);
    }

private:
    DesktopHost *m_host;
    QString m_command;
    QString m_pluginId;
    Settings *m_settings;
    QVBoxLayout *m_contentLayout = nullptr;
    bool m_overlay = false;
    bool m_closing = false;
};

DesktopHost::DesktopHost(PluginManager *manager, Settings *settings, ThemeManager *themeManager,
                         QObject *parent)
    : QObject(parent)
    , m_manager(manager)
    , m_settings(settings)
    , m_themeManager(themeManager)
{
    // 应用被禁用时，它的窗口和界面必须一起消失，不能留下失效的视图。
    connect(manager, &PluginManager::pluginDisabled, this, &DesktopHost::discard);
    // 插件自己请求关窗（保存完成、取消截屏等）走与关闭按钮相同的离开检查。
    connect(manager, &PluginManager::pluginCreated, this, [this](const QString &id, IPlugin *plugin) {
        connect(plugin, &IPlugin::viewCloseRequested, this, [this, id]() { requestClose(id); });
    });
}

DesktopHost::~DesktopHost()
{
    const auto windows = m_windows;
    m_windows.clear();
    for (const auto &window : windows) delete window.data();
}

bool DesktopHost::open(const QString &command, const QString &args)
{
    return open(m_manager->invocation(command, args));
}

bool DesktopHost::open(const PluginInvocation &invocation)
{
    const PluginCommand *descriptor = m_manager->commandDescriptor(invocation.keyword);
    if (!descriptor || !m_manager->isEnabled(invocation.keyword)) return false;
    if (AppWindow *existing = m_windows.value(invocation.pluginId).data()) {
        // 同一应用的另一个命令（如设置页分节）复用窗口，先激活再上前。
        if (IPlugin *plugin = m_manager->plugin(invocation.keyword)) plugin->activate(invocation);
        existing->showApp(invocation.keyword);
        emit appOpened(invocation.keyword);
        return true;
    }
    if (!createWindow(invocation, *descriptor)) return false;
    emit appOpened(invocation.keyword);
    return true;
}

DesktopHost::AppWindow *DesktopHost::createWindow(const PluginInvocation &invocation,
                                                  const PluginCommand &command)
{
    IPlugin *plugin = m_manager->plugin(invocation.keyword);
    if (!plugin) return nullptr;
    plugin->activate(invocation);

    const PluginDescriptor *descriptor = m_manager->descriptor(invocation.pluginId);
    const QString title = descriptor ? descriptor->description : invocation.keyword;
    const bool overlay = command.presentation == PluginPresentation::Overlay;
    auto *window = new AppWindow(this, invocation, title, overlay, m_themeManager, m_settings);
    QWidget *view = plugin->createView(window->contentParent());
    if (!view) {
        delete window;
        return nullptr;
    }
    window->setView(view);
    m_windows.insert(invocation.pluginId, window);
    window->showApp(invocation.keyword);
    return window;
}

void DesktopHost::requestClose(const QString &key, PluginLeaveReason reason,
                               std::function<void(bool)> completed)
{
    AppWindow *window = m_windows.value(resolvePluginId(key)).data();
    if (!window) {
        if (completed) completed(true);
        return;
    }
    if (window->closing()) {
        if (completed) completed(false);
        return;
    }
    window->setClosing(true);
    const QString pluginId = window->pluginId();
    QPointer<DesktopHost> guard(this);
    QPointer<AppWindow> target(window);
    m_manager->requestLeave(window->command(), reason,
        [guard, target, pluginId, completed = std::move(completed)](bool accepted) {
            if (!guard || !target) return;
            target->setClosing(false);
            if (!accepted) {
                emit guard->operationFailed();
                if (completed) completed(false);
                return;
            }
            guard->closeWindow(pluginId, target);
            if (completed) completed(true);
        });
}

void DesktopHost::closeWindow(const QString &pluginId, AppWindow *window)
{
    window->saveGeometryIfNeeded();
    m_windows.remove(pluginId);
    if (IPlugin *plugin = m_manager->plugin(window->command())) {
        plugin->deactivate();
        plugin->releaseInactiveResources();
    }
    const QString command = window->command();
    window->hide();
    window->deleteLater();
    emit appClosed(command);
}

void DesktopHost::requestCloseAll(PluginLeaveReason reason, std::function<void(bool)> completed)
{
    const QStringList ids = m_windows.keys();
    if (ids.isEmpty()) {
        if (completed) completed(true);
        return;
    }
    struct Pending {
        int remaining = 0;
        bool accepted = true;
    };
    auto pending = std::make_shared<Pending>();
    pending->remaining = int(ids.size());
    for (const QString &id : ids) {
        requestClose(id, reason, [pending, completed](bool accepted) {
            pending->accepted = pending->accepted && accepted;
            if (--pending->remaining) return;
            if (completed) completed(pending->accepted);
        });
    }
}

void DesktopHost::discard(const QString &pluginId)
{
    AppWindow *window = m_windows.take(pluginId).data();
    if (!window) return;
    const QString command = window->command();
    window->hide();
    window->deleteLater();
    emit appClosed(command);
}

bool DesktopHost::hasWindow(const QString &key) const
{
    return m_windows.contains(resolvePluginId(key));
}

int DesktopHost::windowCount() const
{
    return int(m_windows.size());
}

QWidget *DesktopHost::windowFor(const QString &key) const
{
    return m_windows.value(resolvePluginId(key)).data();
}

QString DesktopHost::resolvePluginId(const QString &key) const
{
    // 命令关键字和插件 ID 都能定位窗口：设置页分节是同一应用的不同命令。
    if (m_windows.contains(key)) return key;
    const QString id = m_manager->pluginIdForCommand(key);
    return id.isEmpty() ? key : id;
}
