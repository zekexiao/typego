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
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <QWKWidgets/widgetwindowagent.h>

#include <cmath>


namespace {
constexpr QSize DefaultAppWindowSize(960, 640);

// 标题栏齿轮按钮：用意与 TitleBarIconButton 相同的自绘图标，
// 但继承普通 QPushButton，才能让 QWindowKit 的标题栏给它分配几何。
class GridButton final : public QPushButton {
public:
    explicit GridButton(QWidget *parent) : QPushButton(parent)
    {
        setFlat(true);
        setFocusPolicy(Qt::TabFocus);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPushButton::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor color = underMouse() || isDown() ? palette().color(QPalette::WindowText).darker(70)
                                                : palette().color(QPalette::WindowText).lighter(130);
        QPen pen(color, 1.5);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        const QPointF center = QRectF(rect()).center();
        // 齿轮：圆环 + 4 条长齿。8 条细齿在 13px 下会糊成一团。
        painter.drawEllipse(center, 2.6, 2.6);
        for (int i = 0; i < 4; ++i) {
            const qreal angle = i * (M_PI / 2.0) + M_PI / 4.0;
            painter.drawLine(center + QPointF(std::cos(angle) * 3.0, std::sin(angle) * 3.0),
                             center + QPointF(std::cos(angle) * 5.2, std::sin(angle) * 5.2));
        }
    }
};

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
              bool overlay, bool hasSettings, ThemeManager *themeManager, Settings *settings)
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
        // 顺序与 int、stretch 无关，按钮都插在 stretch 之后，对齐右边。
        auto *launcherButton = new QPushButton(
            QCoreApplication::translate("DesktopHost", "Launcher"), titleBar);
        launcherButton->setObjectName(QStringLiteral("titleEmbedButton"));
        launcherButton->setCursor(Qt::PointingHandCursor);
        launcherButton->setToolTip(QCoreApplication::translate("DesktopHost", "Go to the launcher"));
        launcherButton->setAccessibleName(QCoreApplication::translate("DesktopHost", "Go to the launcher"));
        titleLayout->addWidget(launcherButton);
        // 齿轮用普通 QPushButton（图标自绘），QWindowKit 的标题栏只对
        // setHitTestVisible 注册过的子控件分配几何，自绘按钮在离屏平台拿不到位置。
        if (hasSettings) {
            // 用普通 QPushButton：QWindowKit 的标题栏只对 setHitTestVisible 注册过的
            // 子控件分配几何，自绘 TitleBarIconButton 在离屏平台拿不到位置。
            auto *settingsButton = new GridButton(titleBar);
            settingsButton->setObjectName(QStringLiteral("titleSettingsButton"));
            settingsButton->setCursor(Qt::PointingHandCursor);
            settingsButton->setToolTip(QCoreApplication::translate("DesktopHost", "Settings"));
            settingsButton->setAccessibleName(QCoreApplication::translate("DesktopHost", "Settings"));
            settingsButton->setFixedSize(32, 32);
            connect(settingsButton, &QPushButton::clicked, this, [this]() { m_host->openSettings(m_pluginId); });
            titleLayout->addWidget(settingsButton);
            m_settingsButton = settingsButton;
        }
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
        if (m_settingsButton) agent->setHitTestVisible(m_settingsButton, true);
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
        // 标题栏自定义按钮在 QWindowKit 接管后可能保持隐藏，这里显式拉起来。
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
    QPushButton *m_settingsButton = nullptr;
};

// 应用自己的设置窗口：带与应用相同的标题栏，内部直接放插件提供的设置页。
// 设置项即时生效，所以没有「保存」按钮，只有关闭。
class DesktopHost::SettingsWindow final : public QWidget {
public:
    SettingsWindow(DesktopHost *host, const QString &pluginId, const QString &title, QWidget *settings,
                   ThemeManager *themeManager)
        : QWidget(nullptr)
        , m_host(host)
        , m_pluginId(pluginId)
    {
        setObjectName(QStringLiteral("appSettingsWindow"));
        setWindowTitle(title);
        setWindowIcon(QIcon(QStringLiteral(":/assets/icon.png")));
        setAttribute(Qt::WA_DontCreateNativeAncestors);
        setProperty("useWindowMaterial", true);
        resize(560, 440);
        setMinimumSize(420, 320);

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
        titleLayout->addWidget(titleLabel);
        titleLayout->addStretch();
        auto *closeButton = new TitleBarIconButton(TitleBarIconButton::Glyph::Close, themeManager, titleBar);
        closeButton->setObjectName(QStringLiteral("windowCloseButton"));
        closeButton->setToolTip(QCoreApplication::translate("DesktopHost", "Close"));
        closeButton->setAccessibleName(QCoreApplication::translate("DesktopHost", "Close"));
        titleLayout->addWidget(closeButton);

        auto *body = new QWidget(this);
        auto *bodyLayout = new QVBoxLayout(body);
        bodyLayout->setContentsMargins(16, 12, 16, 16);
        bodyLayout->setSpacing(8);
        bodyLayout->addWidget(settings);
        bodyLayout->addStretch();

        layout->addWidget(titleBar);
        layout->addWidget(body, 1);

        agent->setTitleBar(titleBar);
        agent->setSystemButton(QWK::WindowAgentBase::Close, closeButton);
        agent->setHitTestVisible(closeButton, true);
        connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    }

    void showSettings()
    {
        show();
        raise();
        activateWindow();
    }

    QString pluginId() const { return m_pluginId; }

protected:
    // 设置窗口不参与应用的离开检查：关掉它不影响主界面里的未保存内容。
    // 关闭后由 closeEvent 显式销毁，下次打开重新读取当前值。
    void closeEvent(QCloseEvent *event) override
    {
        QWidget::closeEvent(event);
        emit m_host->settingsClosed(m_pluginId);
        deleteLater();
    }

private:
    DesktopHost *m_host;
    QString m_pluginId;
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
    // 设置页和标题栏齿轮共用同一个打开入口。
    manager->setSettingsOpener([this](const QString &pluginId) { return openSettings(pluginId); });
}

DesktopHost::~DesktopHost()
{
    // 打开器捕获了 this，析构前必须解除，否则设置页会在已销毁的宿主上回调。
    m_manager->setSettingsOpener({});
    const auto settingsWindows = m_settingsWindows;
    m_settingsWindows.clear();
    for (const auto &window : settingsWindows) delete window.data();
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
    // 设置入口只对有设置页的应用出现，且覆盖层自己管焦点时不加标题栏。
    const bool hasSettings = descriptor && descriptor->hasSettings && !overlay;
    auto *window = new AppWindow(this, invocation, title, overlay, hasSettings, m_themeManager, m_settings);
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
    if (SettingsWindow *settings = m_settingsWindows.take(pluginId).data()) {
        settings->hide();
        settings->deleteLater();
    }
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

bool DesktopHost::openSettings(const QString &key)
{
    const QString pluginId = resolvePluginId(key);
    const PluginDescriptor *descriptor = m_manager->descriptor(pluginId);
    if (!m_manager->hasSettings(pluginId)) return false;
    // 已经有设置窗口时只前置，不建第二个。
    if (SettingsWindow *existing = m_settingsWindows.value(pluginId).data()) {
        existing->showSettings();
        return true;
    }
    QWidget *settings = m_manager->settingsWidgetForCommand(descriptor->commands.first().keyword);
    if (!settings) return false;
    const QString title = QCoreApplication::translate("DesktopHost", "%1 Settings")
                              .arg(descriptor->description);
    auto *window = new SettingsWindow(this, pluginId, title, settings, m_themeManager);
    m_settingsWindows.insert(pluginId, window);
    connect(window, &QObject::destroyed, this, [this, pluginId]() { m_settingsWindows.remove(pluginId); });
    window->showSettings();
    return true;
}
QString DesktopHost::resolvePluginId(const QString &key) const
{
    // 命令关键字和插件 ID 都能定位窗口：设置页分节是同一应用的不同命令。
    if (m_windows.contains(key)) return key;
    const QString id = m_manager->pluginIdForCommand(key);
    return id.isEmpty() ? key : id;
}
