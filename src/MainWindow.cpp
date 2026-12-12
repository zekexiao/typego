#include "MainWindow.h"

#include "AppLauncher.h"
#include "AppHost.h"
#include "Settings.h"
#include "ThemeManager.h"
#include "UpdateDialog.h"
#include "Updater.h"
#include "utils/IconExtractor.h"
#include "plugins/PluginManager.h"

#include <QWKWidgets/widgetwindowagent.h>

#include <QAbstractListModel>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QCache>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QEnterEvent>
#include <QEvent>
#include <QFileInfo>
#include <QFontInfo>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QHash>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProgressDialog>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QStyle>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QtConcurrent>

#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#endif

namespace {
constexpr int DefaultWindowHeight = 500;
constexpr int DefaultWindowWidth = 960;
// 启动器最小宽度：窄于此值时结果列表和设置侧栏会挤在一起。
constexpr int MinimumWindowWidth = 880;
constexpr int ResultsExtraHeight = 8;

constexpr int InitialVisibleResults = 80;
constexpr int ResultsFetchBatchSize = 120;
constexpr int MaxConcurrentIconLoads = 4;

// 结果项布局常量，配合 32px 图标缓存尺寸，避免上采样发虚。
constexpr int ResultIconSize = 24;
constexpr int ResultItemHPadding = 8;
constexpr int ResultItemVPadding = 4;
constexpr int ResultItemRadius = 8;
constexpr int ResultIconTextGap = 8;
constexpr int ResultTitleSubtitleGap = 2;

// 标题与副标题分开提供，供 ResultItemDelegate 分层绘制。
enum ResultRoles {
    TitleRole = Qt::UserRole + 1,
    SubtitleRole = Qt::UserRole + 2,
};

// 标题栏齿轮按钮：功能自己的设置入口。
// 继承普通 QPushButton 而不是 TitleBarIconButton，QWindowKit 的标题栏
// 只对注册过的控件分配几何，自绘按钮在离屏平台拿不到位置。
class GearButton final : public QPushButton {
public:
    explicit GearButton(QWidget *parent) : QPushButton(parent)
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
        const QColor color = underMouse() || isDown()
            ? palette().color(QPalette::WindowText).darker(70)
            : palette().color(QPalette::WindowText).lighter(130);
        QPen pen(color, 1.5);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        const QPointF center = QRectF(rect()).center();
        // 齿轮：圆环 + 4 条短齿，齿向取正交方向。斜齿在小尺寸下会看成叉号。
        painter.drawEllipse(center, 2.6, 2.6);
        for (int i = 0; i < 4; ++i) {
            const qreal angle = i * (M_PI / 2.0);
            painter.drawLine(center + QPointF(std::cos(angle) * 3.2, std::sin(angle) * 3.2),
                             center + QPointF(std::cos(angle) * 5.0, std::sin(angle) * 5.0));
        }
    }
};

// 副标题比标题小一档形成层级，下限 13px 保证可读。
QFont subtitleFontFor(const QFont &base)
{
    QFont font = base;
    font.setPixelSize(qMax(13, QFontInfo(base).pixelSize() - 1));
    return font;
}

QString titleOf(const QVariantMap &item)
{
    return item.value(QStringLiteral("title"), item.value(QStringLiteral("name"))).toString();
}

QString subtitleOf(const QVariantMap &item)
{
    return item.value(QStringLiteral("subtitle"), item.value(QStringLiteral("desc"))).toString();
}

QString actionTypeOf(const QVariantMap &item)
{
    return item.value(QStringLiteral("action")).toMap().value(QStringLiteral("type")).toString();
}

QString localPathOf(const QVariantMap &item)
{
    const QString path = item.value(QStringLiteral("path")).toString();
    if (!path.isEmpty()) return path;

    const QVariantMap action = item.value(QStringLiteral("action")).toMap();
    const QString type = action.value(QStringLiteral("type")).toString();
    const QString data = action.value(QStringLiteral("data")).toString();
    if ((type == QStringLiteral("openFile") || type == QStringLiteral("openFolder") || type == QStringLiteral("navigate"))
        && !data.isEmpty()) {
        return data;
    }
    return QString();
}

QString extractIconAsync(const QString &filePath, const QString &cacheDir)
{
    // 图标提取逻辑已收敛到 IconExtractor（含应用执行别名支持）
    return IconExtractor::extract(filePath, cacheDir);
}
}

class ResultListModel final : public QAbstractListModel {
public:
    explicit ResultListModel(QObject *parent = nullptr)
        : QAbstractListModel(parent)
        , m_iconCacheDir(QDir::tempPath() + QStringLiteral("/TypeGo/icons"))
    {
        QDir().mkpath(m_iconCacheDir);
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : m_visibleCount;
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return QVariant();
        const AppInfo *app = m_apps.isEmpty() ? nullptr : &m_apps.at(index.row());
        const QVariantMap item = app ? QVariantMap{} : m_results.at(index.row()).toMap();
        if (role == TitleRole) return app ? app->name : titleOf(item);
        if (role == SubtitleRole) return app ? app->desc : subtitleOf(item);
        if (role == Qt::DisplayRole || role == Qt::ToolTipRole) {
            const QString title = app ? app->name : titleOf(item);
            const QString subtitle = app ? app->desc : subtitleOf(item);
            return subtitle.isEmpty() ? title : title + QStringLiteral("\n") + subtitle;
        }
        if (role == Qt::DecorationRole) {
            const QString iconPath = app ? app->iconPath : item.value(QStringLiteral("icon")).toString();
            if (!iconPath.isEmpty()) {
                if (const QIcon *icon = m_icons.object(iconPath)) return *icon;
                const QIcon icon(iconPath);
                m_icons.insert(iconPath, new QIcon(icon));
                return icon;
            }

            const QString localPath = app ? app->path : localPathOf(item);
            if (localPath.isEmpty()) return QVariant();
            if (const QIcon *icon = m_icons.object(localPath)) return *icon;
            scheduleIconLoad(localPath);
        }
        if (role == Qt::UserRole) return app ? app->toMap() : item;
        return QVariant();
    }

    bool canFetchMore(const QModelIndex &parent = QModelIndex()) const override
    {
        Q_UNUSED(parent)
        return false;
    }

    void fetchMore(const QModelIndex &parent = QModelIndex()) override
    {
        Q_UNUSED(parent)
        fetchNextBatch();
    }

    bool hasMore() const
    {
        return m_visibleCount < totalCount();
    }

    void fetchNextBatch()
    {
        if (!hasMore()) return;

        const int first = m_visibleCount;
        const int count = qMin(ResultsFetchBatchSize, totalCount() - m_visibleCount);
        beginInsertRows(QModelIndex(), first, first + count - 1);
        m_visibleCount += count;
        endInsertRows();
    }

    void setResults(const QVariantList &results, const QList<AppInfo> &apps)
    {
        Q_ASSERT(results.isEmpty() || apps.isEmpty());
        beginResetModel();
        m_results = results;
        m_apps = apps;
        m_visibleCount = qMin(InitialVisibleResults, totalCount());
        m_iconQueue.clear();
        m_queuedIcons.clear();
        endResetModel();
    }

private:
    qsizetype totalCount() const { return m_apps.isEmpty() ? m_results.size() : m_apps.size(); }

    void scheduleIconLoad(const QString &path) const
    {
        if (m_icons.contains(path) || m_pendingIcons.contains(path) || m_queuedIcons.contains(path)) return;
        m_iconQueue.append(path);
        m_queuedIcons.insert(path);
        startQueuedIconLoads();
    }

    void startQueuedIconLoads() const
    {
        while (!m_iconQueue.isEmpty() && m_pendingIcons.size() < MaxConcurrentIconLoads) {
            const QString path = m_iconQueue.takeFirst();
            m_queuedIcons.remove(path);
            m_pendingIcons.insert(path);

            auto *watcher = new QFutureWatcher<QString>(const_cast<ResultListModel *>(this));
            auto *self = const_cast<ResultListModel *>(this);
            QObject::connect(watcher, &QFutureWatcher<QString>::finished, self, [self, watcher, path]() {
                const QString iconPath = watcher->result();
                watcher->deleteLater();
                self->m_pendingIcons.remove(path);
                // 缓存失败结果，避免不可读取的路径在每次重绘时反复排队。
                self->m_icons.insert(path, new QIcon(iconPath));
                if (!iconPath.isEmpty()) {
                    for (int row = 0; row < self->rowCount(); ++row) {
                        const auto localPath = self->m_apps.isEmpty()
                            ? localPathOf(self->m_results.at(row).toMap()) : self->m_apps.at(row).path;
                        if (localPath == path) {
                            const QModelIndex idx = self->index(row, 0);
                            emit self->dataChanged(idx, idx, {Qt::DecorationRole});
                        }
                    }
                }
                self->startQueuedIconLoads();
            });
            watcher->setFuture(QtConcurrent::run(extractIconAsync, path, m_iconCacheDir));
        }
    }

    QVariantList m_results;
    QList<AppInfo> m_apps;
    int m_visibleCount = 0;
    QString m_iconCacheDir;
    mutable QCache<QString, QIcon> m_icons{256};
    mutable QSet<QString> m_pendingIcons;
    mutable QSet<QString> m_queuedIcons;
    mutable QStringList m_iconQueue;
};

// TitleBarIconButton 的实现放在 TitleBarButton.cpp（typego_core 静态库）里。
// 这里绝不能再写一份同名定义：静态库按需拉取对象文件，主程序已定义同名符号时
// 库里的实现不会进链接，Back 字形会静默失效。

ResultItemDelegate::ResultItemDelegate(ThemeManager *themeManager, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_themeManager(themeManager)
{
}

QSize ResultItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    Q_UNUSED(index)
    const QFont subtitleFont = subtitleFontFor(option.font);
    const int textHeight = QFontMetrics(option.font).height()
        + ResultTitleSubtitleGap + QFontMetrics(subtitleFont).height();
    const int contentHeight = qMax(ResultIconSize, textHeight);
    return QSize(option.rect.width(), contentHeight + ResultItemVPadding * 2);
}

void ResultItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const QColor selection = m_themeManager ? m_themeManager->selection() : option.palette.color(QPalette::Highlight);
    const QColor hover = m_themeManager ? m_themeManager->hover() : option.palette.color(QPalette::Mid);
    const QColor titleColor = m_themeManager ? m_themeManager->text() : option.palette.color(QPalette::Text);
    const QColor subtitleColor = m_themeManager ? m_themeManager->textSecondary() : option.palette.color(QPalette::PlaceholderText);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    const QRectF background = QRectF(option.rect).adjusted(3.0, 1.0, -3.0, -1.0);
    const bool selected = option.state & QStyle::State_Selected;
    if (selected) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selection);
        painter->drawRoundedRect(background, ResultItemRadius, ResultItemRadius);
    } else if (option.state & QStyle::State_MouseOver) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(hover);
        painter->drawRoundedRect(background, ResultItemRadius, ResultItemRadius);
    }

    // 图标列固定宽度，无图标时留白保证标题对齐。
    QRect iconRect(QPoint(), QSize(ResultIconSize, ResultIconSize));
    iconRect.moveLeft(qRound(background.left() + ResultItemHPadding));
    iconRect.moveCenter(QPoint(iconRect.center().x(), qRound(background.center().y())));
    const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    if (!icon.isNull()) {
        icon.paint(painter, iconRect, Qt::AlignCenter);
    }

    const QString title = index.data(TitleRole).toString();
    const QString subtitle = index.data(SubtitleRole).toString();
    const int textLeft = iconRect.right() + 1 + ResultIconTextGap;
    const int textRight = qRound(background.right() - ResultItemHPadding);
    const int availableWidth = qMax(0, textRight - textLeft);
    QRect textRect(textLeft, option.rect.top(), availableWidth, option.rect.height());

    const QFont subtitleFont = subtitleFontFor(option.font);
    QFont titleFont = option.font;
    if (selected) titleFont.setWeight(QFont::DemiBold);
    const QFontMetrics titleMetrics(titleFont);
    const QFontMetrics subtitleMetrics(subtitleFont);
    const int blockHeight = subtitle.isEmpty()
        ? titleMetrics.height()
        : titleMetrics.height() + ResultTitleSubtitleGap + subtitleMetrics.height();
    int baselineTop = textRect.center().y() - blockHeight / 2;

    const QColor paintTitle = selected
        ? (m_themeManager ? m_themeManager->accentText() : option.palette.color(QPalette::HighlightedText))
        : titleColor;
    painter->setFont(titleFont);
    painter->setPen(paintTitle);
    painter->drawText(QRect(textRect.left(), baselineTop, availableWidth, titleMetrics.height()),
                      Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                      titleMetrics.elidedText(title, Qt::ElideRight, availableWidth));

    if (!subtitle.isEmpty()) {
        baselineTop += titleMetrics.height() + ResultTitleSubtitleGap;
        // 路径类副标题从中间省略，保留头尾信息。
        painter->setFont(subtitleFont);
        painter->setPen(subtitleColor);
        painter->drawText(QRect(textRect.left(), baselineTop, availableWidth, subtitleMetrics.height()),
                          Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                          subtitleMetrics.elidedText(subtitle, Qt::ElideMiddle, availableWidth));
    }

    painter->restore();
}

ManagementIcon::ManagementIcon(QWidget *parent)
    : QWidget(parent)
    , m_icon(QStringLiteral(":/assets/icon.png"))
{
    setFixedSize(28, 28);
    setAttribute(Qt::WA_TranslucentBackground);
    setAutoFillBackground(false);
    setCursor(Qt::PointingHandCursor);
    // 让设置入口可键盘到达，不只能鼠标点击。
    setFocusPolicy(Qt::TabFocus);
    setAccessibleName(tr("Open settings"));
}

void ManagementIcon::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
        emit clicked();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ManagementIcon::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void ManagementIcon::leaveEvent(QEvent *event)
{
    m_hovered = false;
    m_pressed = false;
    update();
    QWidget::leaveEvent(event);
}

void ManagementIcon::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressed = true;
        update();
    }
    QWidget::mousePressEvent(event);
}

void ManagementIcon::mouseReleaseEvent(QMouseEvent *event)
{
    const bool activate = m_pressed && event->button() == Qt::LeftButton
        && rect().contains(event->position().toPoint());
    m_pressed = false;
    update();
    if (activate) emit clicked();
    QWidget::mouseReleaseEvent(event);
}

void ManagementIcon::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int hoverSize = 26;
    const QRect hoverRect((width() - hoverSize) / 2, (height() - hoverSize) / 2, hoverSize, hoverSize);
    if (m_hovered || m_pressed) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_pressed ? QColor(128, 128, 128, 76) : QColor(128, 128, 128, 45));
        painter.drawEllipse(hoverRect);
    }
    if (hasFocus()) {
        QPen focusPen(palette().highlight().color());
        focusPen.setWidthF(1.6);
        painter.setPen(focusPen);
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(hoverRect.adjusted(-1, -1, 1, 1));
    }
    const int iconSize = 18;
    const QRect iconRect((width() - iconSize) / 2, (height() - iconSize) / 2, iconSize, iconSize);
    m_icon.paint(&painter, iconRect, Qt::AlignCenter, QIcon::Normal);
}

CommandLineEdit::CommandLineEdit(QWidget *parent)
        : QFrame(parent)
        , m_badge(new QLabel(this))
        , m_editor(new QLineEdit(this))
        , m_managementIcon(new ManagementIcon(this))
    {
        setObjectName(QStringLiteral("commandInput"));
        // 输入框保持固定高度：窗口变高时多出来的空间交给结果列表，
        // 输入框一旦跟着长，就会变成一大片空白。
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(10, 3, 6, 3);
        layout->setSpacing(6);
        m_badge->setObjectName(QStringLiteral("commandBadge"));
        m_badge->hide();
        m_editor->setObjectName(QStringLiteral("commandArgumentEdit"));
        m_managementIcon->setToolTip(tr("Open settings"));

        layout->addWidget(m_badge);
        layout->addWidget(m_editor, 1);
        layout->addWidget(m_managementIcon, 0, Qt::AlignCenter);
        setFocusProxy(m_editor);
        setProperty("focused", false);
        m_editor->installEventFilter(this);
        connect(m_managementIcon, &ManagementIcon::clicked, this, &CommandLineEdit::managementRequested);

        connect(m_editor, &QLineEdit::textChanged, this, [this](const QString &value) {
            if (m_updating) return;
            if (m_command.isEmpty()) {
                const int separator = value.indexOf(QLatin1Char(' '));
                if (separator < 0) return;
                const QString candidate = separator < 0 ? value : value.left(separator);
                if (m_commands.contains(candidate)) {
                    setToken(candidate, value.mid(separator + 1));
                }
            }
        });
}

void CommandLineEdit::setCommands(const QStringList &commands)
{
        m_commands = QSet<QString>(commands.cbegin(), commands.cend());
}

void CommandLineEdit::setPlaceholderText(const QString &text)
{
        m_defaultPlaceholder = text;
        m_editor->setPlaceholderText(text);
}

QString CommandLineEdit::text() const
{
        if (m_command.isEmpty()) return m_editor->text();
        return m_command + QLatin1Char(' ') + m_editor->text();
}

void CommandLineEdit::setText(const QString &text)
{
        const int separator = text.indexOf(QLatin1Char(' '));
        const QString candidate = separator < 0 ? text : text.left(separator);
        if (separator >= 0 && m_commands.contains(candidate)) {
            setToken(candidate, text.mid(separator + 1));
        } else {
            clearToken(text);
        }
}

QLineEdit *CommandLineEdit::editor() const
{
        return m_editor;
}

bool CommandLineEdit::eventFilter(QObject *watched, QEvent *event)
{
        if (watched == m_editor && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
            setFocused(event->type() == QEvent::FocusIn);
        }
        if (watched == m_editor && event->type() == QEvent::KeyPress && !m_command.isEmpty()) {
            auto *keyEvent = static_cast<QKeyEvent *>(event);
            if (keyEvent->key() == Qt::Key_Backspace && m_editor->cursorPosition() == 0
                && !m_editor->hasSelectedText()) {
                const QString command = m_command;
                clearToken(command);
                return true;
            }
        }
        return QFrame::eventFilter(watched, event);
}

void CommandLineEdit::setFocused(bool focused)
{
        if (property("focused").toBool() == focused) return;
        setProperty("focused", focused);
        // 动态属性变化需要重新 polish 才能命中样式表的 [focused="true"] 规则。
        style()->polish(this);
        update();
}

void CommandLineEdit::setToken(const QString &command, const QString &arguments)
{
        m_updating = true;
        m_command = command;
        m_badge->setText(command);
        m_badge->show();
        m_editor->setText(arguments);
        m_editor->setPlaceholderText(tr("Type arguments..."));
        m_editor->setCursorPosition(arguments.size());
        m_updating = false;
}

void CommandLineEdit::clearToken(const QString &value)
{
        m_updating = true;
        m_command.clear();
        m_badge->hide();
        m_editor->setText(value);
        m_editor->setPlaceholderText(m_defaultPlaceholder);
        m_editor->setCursorPosition(value.size());
        m_updating = false;
}

MainWindow::MainWindow(AppLauncher *launcher, PluginManager *pluginManager, AppHost *host,
                       Settings *settings, Updater *updater, ThemeManager *themeManager, QWidget *parent)
    : QWidget(parent)
    , m_launcher(launcher)
    , m_pluginManager(pluginManager)
    , m_host(host)
    , m_settings(settings)
    , m_updater(updater)
    , m_themeManager(themeManager)
{
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    setProperty("useWindowMaterial", true);
    setWindowTitle(QStringLiteral("TypeGo"));
    resize(DefaultWindowWidth, DefaultWindowHeight);
    setMinimumWidth(MinimumWindowWidth);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *windowAgent = new QWK::WidgetWindowAgent(this);
    windowAgent->setup(this);

    auto *titleBar = new QWidget(this);
    m_titleBar = titleBar;
    titleBar->setObjectName(QStringLiteral("windowTitleBar"));
    titleBar->setFixedHeight(36);
    titleBar->installEventFilter(this);
    auto *titleLayout = new QHBoxLayout(titleBar);
    titleLayout->setContentsMargins(8, 0, 8, 0);
    // 左侧槽位与右侧等宽，标题才能落在窗口真正的水平中线上。
    auto *leftSlot = new QWidget(titleBar);
    leftSlot->setObjectName(QStringLiteral("titleBackSlot"));
    leftSlot->setAutoFillBackground(false);
    leftSlot->setFixedWidth(100);
    auto *leftSlotLayout = new QHBoxLayout(leftSlot);
    leftSlotLayout->setContentsMargins(0, 0, 0, 0);
    leftSlotLayout->setSpacing(0);
    // 返回键：从功能界面退回搜索结果，承载功能时才出现。
    m_backButton = new TitleBarIconButton(TitleBarIconButton::Glyph::Back, themeManager, leftSlot);
    m_backButton->setObjectName(QStringLiteral("titleBackButton"));
    m_backButton->setToolTip(tr("Back to results"));
    m_backButton->setAccessibleName(tr("Back"));
    m_backButton->hide();
    leftSlotLayout->addWidget(m_backButton);
    leftSlotLayout->addStretch();
    m_titleLabel = new QLabel(QStringLiteral("TypeGo"), titleBar);
    m_titleLabel->setObjectName(QStringLiteral("windowTitle"));
    m_titleLabel->setAlignment(Qt::AlignCenter);
    titleLayout->addWidget(leftSlot);
    titleLayout->addStretch();
    titleLayout->addWidget(m_titleLabel);
    titleLayout->addStretch();
    auto *closeSlot = new QWidget(titleBar);
    closeSlot->setObjectName(QStringLiteral("titleBackSlot"));
    closeSlot->setFixedWidth(100);
    auto *closeSlotLayout = new QHBoxLayout(closeSlot);
    closeSlotLayout->setContentsMargins(0, 0, 0, 0);
    closeSlotLayout->setSpacing(0);
    closeSlotLayout->addStretch();
    // 齿轮：打开当前功能自己的设置页，承载的功能没有设置页时不出现。
    m_settingsButton = new GearButton(closeSlot);
    m_settingsButton->setObjectName(QStringLiteral("titleSettingsButton"));
    m_settingsButton->setCursor(Qt::PointingHandCursor);
    m_settingsButton->setToolTip(tr("Settings"));
    m_settingsButton->setAccessibleName(tr("Settings"));
    m_settingsButton->setFixedSize(32, 32);
    m_settingsButton->hide();
    connect(m_settingsButton, &QPushButton::clicked, this, [this]() {
        m_host->openSettings(m_host->hostedPluginId());
    });
    closeSlotLayout->addWidget(m_settingsButton);
    auto *closeButton = new TitleBarIconButton(TitleBarIconButton::Glyph::Close, themeManager, closeSlot);
    closeButton->setObjectName(QStringLiteral("windowCloseButton"));
    closeButton->setToolTip(tr("Close"));
    closeButton->setAccessibleName(tr("Close"));
    closeSlotLayout->addWidget(closeButton);
    titleLayout->addWidget(closeSlot);
    windowAgent->setTitleBar(titleBar);
    windowAgent->setSystemButton(QWK::WindowAgentBase::Close, closeButton);
    windowAgent->setHitTestVisible(closeButton, true);
    windowAgent->setHitTestVisible(m_backButton, true);
    windowAgent->setHitTestVisible(m_settingsButton, true);
    connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    connect(m_backButton, &QPushButton::clicked, this, [this]() { handleEscape(); });
    layout->addWidget(titleBar);
    applyTaskbarVisibility();

    // 启动器只有这一个窗口：搜索结果页与功能承载页在同一堆叠里切换。
    m_stack = new QStackedWidget(this);
    m_stack->setObjectName(QStringLiteral("launcherStack"));
    m_searchPage = new QWidget(m_stack);
    auto *contentLayout = new QVBoxLayout(m_searchPage);
    contentLayout->setContentsMargins(8, 2, 8, 8);
    contentLayout->setSpacing(6);
    m_stack->addWidget(m_searchPage);
    m_stack->addWidget(m_host->container());
    layout->addWidget(m_stack, 1);

    auto *searchEdit = new CommandLineEdit;
    searchEdit->setCommands(m_pluginManager->commands());
    m_searchEdit = searchEdit;
    m_searchEdit->setPlaceholderText(tr("Search apps or commands"));
    connect(m_searchEdit, &CommandLineEdit::managementRequested, this, [this]() {
        openApp(QStringLiteral("user"));
    });
    contentLayout->addWidget(m_searchEdit);

    m_commandLabel = new QLabel;
    m_commandLabel->setObjectName(QStringLiteral("muted"));
    m_commandLabel->hide();
    contentLayout->addWidget(m_commandLabel);

    m_pinnedPanel = new QWidget;
    m_pinnedLayout = new QHBoxLayout(m_pinnedPanel);
    m_pinnedLayout->setContentsMargins(0, 0, 0, 0);
    m_pinnedLayout->setSpacing(6);
    contentLayout->addWidget(m_pinnedPanel);

    m_resultsModel = new ResultListModel(this);
    m_resultsList = new QListView;
    m_resultsList->setModel(m_resultsModel);
    // 搜索结果由委托绘制，需要鼠标跟踪才能拿到 State_MouseOver 做悬停反馈。
    m_resultsList->setObjectName(QStringLiteral("searchResults"));
    m_resultsList->setItemDelegate(new ResultItemDelegate(themeManager, m_resultsList));
    m_resultsList->setMouseTracking(true);
    m_resultsList->viewport()->setMouseTracking(true);
    if (themeManager) {
        // 主题切换时自绘颜色不在样式表里，需主动重绘可见行。
        connect(themeManager, &ThemeManager::paletteChanged, m_resultsList, [this]() {
            m_resultsList->viewport()->update();
        });
    }
    connect(m_resultsModel, &QAbstractItemModel::rowsInserted, this, [this]() {
        scheduleResultsLayout();
    });
    m_resultsList->setIconSize(QSize(ResultIconSize, ResultIconSize));
    m_resultsList->setUniformItemSizes(true);
    m_resultsList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_resultsList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultsList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_resultsList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_resultsList->setTextElideMode(Qt::ElideMiddle);
    m_resultsList->setWordWrap(false);
    connect(m_resultsList->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        auto *bar = m_resultsList->verticalScrollBar();
        if (!bar || !m_resultsModel->hasMore()) return;
        if (bar->maximum() - value <= bar->singleStep() * 2) {
            m_resultsModel->fetchNextBatch();
        }
    });
    connect(m_pluginManager, &PluginManager::actionFinished, this, &MainWindow::applyExecutionResult);
    // 承载区内容变化：启动器切页、改标题栏，并按功能调整窗口尺寸。
    connect(m_host, &AppHost::hostedChanged, this, &MainWindow::applyHostState);
    connect(m_host, &AppHost::operationFailed, this, [this]() {
        QMessageBox::warning(this, tr("Action failed"), tr("The application could not be closed. Save your changes and try again."));
    });
    contentLayout->addWidget(m_resultsList, 1);

    auto *debounce = new QTimer(this);
    m_searchDebounce = debounce;
    debounce->setInterval(120);
    debounce->setSingleShot(true);
    connect(m_searchEdit->editor(), &QLineEdit::textChanged, debounce, qOverload<>(&QTimer::start));
    connect(debounce, &QTimer::timeout, this, &MainWindow::performSearch);
    connect(m_searchEdit->editor(), &QLineEdit::textChanged, m_pluginManager, &PluginManager::cancelQuery);
    connect(m_pluginManager, &PluginManager::queryFinished, this, [this](const PluginQueryResult &result) {
        if (result.id != m_activeQueryId || m_searchEdit->text() != m_lastSearchText) return;
        const QVariantMap selected = currentItemData();
        setResults(result.items);
        // 按结果身份保留选择，异步更新不应把用户拉回第一项。
        const QVariant stableId = selected.value(QStringLiteral("id"));
        for (int index = 0; index < result.items.size(); ++index) {
            const QVariantMap item = result.items.at(index).toMap();
            if ((stableId.isValid() && item.value(QStringLiteral("id")) == stableId)
                || (!stableId.isValid() && item == selected)) {
                while (index >= m_resultsModel->rowCount() && m_resultsModel->hasMore()) m_resultsModel->fetchNextBatch();
                m_resultsList->setCurrentIndex(m_resultsModel->index(index, 0));
                break;
            }
        }
        scheduleResultsLayout();
    });
    connect(m_searchEdit->editor(), &QLineEdit::returnPressed, this, &MainWindow::launchCurrent);
    connect(m_resultsList, &QListView::clicked, this, [this](const QModelIndex &index) {
        if (m_settings->appLaunchRequiresDoubleClick() || m_commandMode) return;
        if (m_searchEdit->text() != m_lastSearchText) {
            performSearch();
            return;
        }
        if (index.data(Qt::UserRole).toMap().value(QStringLiteral("path")).toString().isEmpty()) return;
        launchCurrent();
    });
    connect(m_resultsList, &QListView::doubleClicked, this, [this](const QModelIndex &) {
        if (m_searchEdit->text() != m_lastSearchText) {
            performSearch();
            return;
        }
        if (m_settings->appLaunchRequiresDoubleClick() || m_commandMode) launchCurrent();
    });
    connect(m_resultsList, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QModelIndex index = m_resultsList->indexAt(pos);
        if (!index.isValid()) return;
        const QVariantMap item = index.data(Qt::UserRole).toMap();
        const QString path = localPathOf(item);
        if (path.isEmpty()) return;
        QMenu menu(this);
        QAction *pinAction = menu.addAction(m_launcher->isPinned(path) ? tr("Unpin from Start") : tr("Pin to Start"));
        if (menu.exec(m_resultsList->viewport()->mapToGlobal(pos)) == pinAction) {
            if (m_launcher->isPinned(path)) {
                m_launcher->unpinApp(path);
            } else {
                m_launcher->pinApp(path, titleOf(item), item.value(QStringLiteral("icon")).toString());
            }
        }
    });
    m_resultsList->setContextMenuPolicy(Qt::CustomContextMenu);

    m_resultShortcuts = {
        new QShortcut(QKeySequence(Qt::Key_Down), this, [this]() { moveSelection(1); }),
        new QShortcut(QKeySequence(Qt::Key_Up), this, [this]() { moveSelection(-1); }),
        new QShortcut(QKeySequence(QStringLiteral("Ctrl+N")), this, [this]() { moveSelection(1); }),
        new QShortcut(QKeySequence(QStringLiteral("Ctrl+P")), this, [this]() { moveSelection(-1); })
    };
    new QShortcut(QKeySequence(Qt::Key_Escape), this, [this]() { handleEscape(); });

    connect(m_launcher, &AppLauncher::pinsChanged, this, &MainWindow::rebuildPinnedApps);
    auto refreshSearch = [this]() {
        performSearch();
    };
    connect(m_launcher, &AppLauncher::appsChanged, this, refreshSearch);
    connect(m_settings, &Settings::showAllAppsWhenSearchEmptyChanged, this, refreshSearch);
    connect(m_settings, &Settings::showInTaskbarChanged, this, &MainWindow::applyTaskbarVisibility);
    if (m_updater) {
        connect(m_updater, &Updater::updateAvailable, this,
                [this](const ReleaseParser::Result &result, UpdateCheckGate::Mode mode) {
                    showUpdateDialog(result, mode);
                });
        connect(m_updater, &Updater::downloadStarted, this, [this]() {
            if (m_downloadDialog) delete m_downloadDialog;
            m_downloadDialog = new QProgressDialog(tr("Downloading update..."), tr("Cancel"), 0, 0, this);
            m_downloadDialog->setWindowModality(Qt::WindowModal);
            connect(m_downloadDialog, &QProgressDialog::canceled, m_updater, &Updater::cancelDownload);
            m_downloadDialog->show();
        });
        connect(m_updater, &Updater::downloadProgress, this, [this](qint64 received, qint64 total) {
            if (!m_downloadDialog) return;
            if (total > 0) {
                m_downloadDialog->setRange(0, 100);
                m_downloadDialog->setValue(static_cast<int>((received * 100) / total));
            }
        });
        connect(m_updater, &Updater::downloadFinished, this, [this]() {
            if (m_downloadDialog) m_downloadDialog->close();
        });
        connect(m_updater, &Updater::downloadError, this, [this](const QString &message) {
            if (m_downloadDialog) m_downloadDialog->close();
            QMessageBox::warning(this, tr("Update failed"), message);
        });
    }

    rebuildPinnedApps();
    performSearch();
}

MainWindow::~MainWindow() = default;

void MainWindow::showUpdateDialog(const ReleaseParser::Result &result, UpdateCheckGate::Mode mode)
{
    // 自动检查已经提示过同一版本时不再重复弹窗；手动检查始终给用户看。
    if (mode == UpdateCheckGate::Mode::Automatic && result.latestVersion == m_announcedUpdateVersion) {
        return;
    }
    m_announcedUpdateVersion = result.latestVersion;

    // 已经有弹窗时只刷新内容并前置，不新建窗口，避免自动与手动检查叠出两个提示。
    if (m_updateDialog) {
        m_updateDialog->applyResult(result);
        m_updateDialog->raise();
        m_updateDialog->activateWindow();
        return;
    }

    auto *dialog = new UpdateDialog(result, this);
    m_updateDialog = dialog;
    connect(dialog, &UpdateDialog::updateRequested, this, [this](const QString &url) {
        if (m_updater) m_updater->downloadAndInstall(url);
    });
    connect(dialog, &QDialog::finished, this, [this, dialog]() {
        if (m_updateDialog == dialog) m_updateDialog = nullptr;
        dialog->deleteLater();
    });
    dialog->open();
}

void MainWindow::requestHide()
{
    // 承载着功能时先走离开检查：有未保存内容就留在原地，不把窗口藏起来。
    if (!m_host->hostedCommand().isEmpty()) {
        m_host->requestBack(PluginLeaveReason::Hide);
        return;
    }
    hide();
}

void MainWindow::showAndActivate()
{
    show();
    raise();
    activateWindow();
    // 承载功能时焦点留给功能界面，搜索框只在搜索页接收输入。
    if (m_stack->currentIndex() == SearchPage) m_searchEdit->setFocus();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    event->ignore();
    requestHide();
}

bool MainWindow::event(QEvent *event)
{
    if (event->type() == QEvent::WindowDeactivate && m_settings->autoHideOnFocusLoss()) {
        QTimer::singleShot(50, this, [this]() {
            if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return;
            QWidget *active = QApplication::activeWindow();
            if (active && isAncestorOf(active)) return;
            if (!isActiveWindow() && m_settings->autoHideOnFocusLoss()) requestHide();
        });
    }
    return QWidget::event(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_titleBar) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                m_titleBarDragging = true;
                m_titleBarDragGlobalPos = mouseEvent->globalPosition().toPoint();
                m_titleBarDragWindowPos = frameGeometry().topLeft();
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (m_titleBarDragging && (mouseEvent->buttons() & Qt::LeftButton)) {
                move(m_titleBarDragWindowPos + mouseEvent->globalPosition().toPoint() - m_titleBarDragGlobalPos);
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto *mouseEvent = static_cast<QMouseEvent *>(event);
            if (mouseEvent->button() == Qt::LeftButton && m_titleBarDragging) {
                m_titleBarDragging = false;
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::Leave && m_titleBarDragging) {
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (!event->spontaneous() || !m_resultsList->isVisible() || m_resultsModel->rowCount() == 0) return;

    m_resultsMaximumWindowHeight = event->size().height();
    m_resultsList->setFixedHeight(resultsHeightForWindow(event->size().height()));
}

void MainWindow::performSearch()
{
    m_searchDebounce->stop();
    m_activeQueryId = 0;

    const QString text = m_searchEdit->text();
    m_lastSearchText = text;
    const QString trimmed = text.trimmed();
    QVariantList results;
    QList<AppInfo> apps;
    m_commandMode = false;
    m_currentCmd.clear();

    QString args;
    commandParts(&m_currentCmd, &args);
    if (!m_currentCmd.isEmpty()) {
        m_commandMode = true;
        const IPlugin::LaunchMode mode = m_pluginManager->launchModeForCommand(m_currentCmd, args);
        // 能直接开窗的命令在敲完空格且开了自动进入时直接开独立窗口，不留在结果页。
        if (mode == IPlugin::LaunchMode::FullView && args.trimmed().isEmpty()
            && text.contains(QLatin1Char(' '))
            && m_pluginManager->autoEnterForCommand(m_currentCmd)) {
            if (!openApp(m_currentCmd, args)) {
                QMessageBox::warning(this, tr("Action failed"),
                                     tr("The selected item could not be opened or executed."));
            }
            return;
        }
        const PluginQueryResult reply = m_pluginManager->startQuery(m_currentCmd, args);
        m_activeQueryId = reply.id;
        results = reply.items;
    } else if (!trimmed.isEmpty() || m_settings->showAllAppsWhenSearchEmpty()) {
        apps = m_launcher->search(text);
    }

    const bool needsFallback = apps.isEmpty() && results.isEmpty() && !trimmed.isEmpty();
    if (needsFallback && m_launcher->isScanning()
        && (!m_commandMode || m_currentCmd == QStringLiteral("app"))) {
        QVariantMap item;
        item["title"] = tr("Scanning applications...");
        item["subtitle"] = tr("Please wait for application indexing to finish.");
        item["action"] = QVariantMap{{"type", "none"}};
        results.append(item);
    }

    if (needsFallback && results.isEmpty()
        && m_settings->searchEngine() == QStringLiteral("File Search")
        && m_settings->isPluginEnabled(QStringLiteral("file"))
        && m_pluginManager->plugin(QStringLiteral("file"))) {
        results = queryFiles(trimmed);
    }

    if (needsFallback && results.isEmpty()) {
        const QString url = searchUrl(trimmed);
        if (!url.isEmpty()) {
            QVariantMap searchItem;
            searchItem["title"] = tr("Search \"%1\"").arg(trimmed);
            searchItem["subtitle"] = tr("Search with %1").arg(m_settings->searchEngine());
            QVariantMap action;
            action["type"] = QStringLiteral("openUrl");
            action["data"] = url;
            searchItem["action"] = action;
            results << searchItem;
        }
        if (m_settings->searchEngine() != QStringLiteral("File Search")
            && m_settings->isPluginEnabled(QStringLiteral("file"))
            && m_pluginManager->plugin(QStringLiteral("file"))) {
            QVariantMap fileItem;
            fileItem["title"] = tr("Search files \"%1\"").arg(trimmed);
#ifdef Q_OS_WIN
            fileItem["subtitle"] = tr("Search with Everything");
#else
            fileItem["subtitle"] = tr("Search with fd or find");
#endif
            fileItem["icon"] = "";
            QVariantMap action;
            action["type"] = QStringLiteral("fileSearch");
            action["data"] = trimmed;
            fileItem["action"] = action;
            results << fileItem;
        }
    }

    setResults(results, apps);
    updateCommandBar();
    m_pinnedPanel->setVisible(m_launcher->hasPinnedApps() && text.isEmpty() && !m_commandMode);
}

void MainWindow::launchCurrent()
{
    // 回车和点击都必须与当前输入一致，且不能重置用户已选中的最新结果。
    if (m_searchEdit->text() != m_lastSearchText) performSearch();
    if (m_commandMode) {
        QString command;
        QString args;
        commandParts(&command, &args);
        if (const PluginCommand *descriptor = m_pluginManager->commandDescriptor(command);
            descriptor && descriptor->directActivation) {
            applyExecutionResult(m_pluginManager->invocation(command, args),
                m_pluginManager->invoke(command, args, PluginInvocation::Source::Search));
            return;
        }
        const IPlugin::LaunchMode mode = m_pluginManager->launchModeForCommand(command, args);
        // 有自己界面的功能直接开独立窗口，不再内嵌到启动器里。
        if (mode != IPlugin::LaunchMode::List && openApp(command, args)) return;
        // 输入已刷新，直接执行当前选中结果，避免重查后意外跳回首项。
    }

    const QVariantMap item = currentItemData();
    if (item.isEmpty()) return;
    const QVariantMap action = item.value(QStringLiteral("action")).toMap();
    if (action.value(QStringLiteral("type")).toString() == QStringLiteral("fileSearch")) {
        const QString query = action.value(QStringLiteral("data")).toString();
        if (query.isEmpty()) return;
        setResults(queryFiles(query));
        updateCommandBar();
        return;
    }
    if (!action.isEmpty() && action.value(QStringLiteral("type")).toString() != QStringLiteral("none")) {
        PluginInvocation call = m_pluginManager->invocation(action.value(QStringLiteral("plugin")).toString());
        call.action = action;
        applyExecutionResult(call, m_pluginManager->executeActionResult(action));
        return;
    }
    const QString path = item.value(QStringLiteral("path")).toString();
    if (!path.isEmpty()) {
        launchPath(path);
    }
}

QVariantList MainWindow::queryFiles(const QString &query)
{
    const PluginQueryResult reply = m_pluginManager->startQuery(QStringLiteral("file"), query.trimmed());
    m_activeQueryId = reply.id;
    return reply.items;
}

void MainWindow::launchPath(const QString &path)
{
    if (m_launcher->launch(path)) requestHide();
    else QMessageBox::warning(this, tr("Cannot open item"),
                              tr("Cannot open %1. Check that the file exists and an application is installed to open it.").arg(path));
}

void MainWindow::handleEscape()
{
    // 分层退出：设置子页 -> 功能界面 -> 清空输入 -> 隐藏窗口。
    if (!m_host->hostedCommand().isEmpty()) {
        m_host->requestBack(PluginLeaveReason::Navigate);
        return;
    }
    if (!m_searchEdit->text().isEmpty()) {
        m_searchEdit->setText(QString());
        return;
    }
    requestHide();
}

void MainWindow::applyHostState()
{
    const QString command = m_host->hostedCommand();
    const bool hosting = !command.isEmpty();
    m_backButton->setVisible(hosting);
    m_settingsButton->setVisible(hosting && m_host->hostedHasSettings());

    if (!hosting) {
        m_titleLabel->setText(QStringLiteral("TypeGo"));
        m_hostedPluginId.clear();
        if (m_stack->currentIndex() == SearchPage) return;
        m_stack->setCurrentIndex(SearchPage);
        // 回到搜索页：窗口尺寸属于用户，不做强制回写，结果区高度交给布局重算。
        setMinimumWidth(MinimumWindowWidth);
        m_searchEdit->setText(QString());
        m_searchDebounce->stop();
        m_lastSearchText.clear();
        m_activeQueryId = 0;
        m_pluginManager->cancelQuery();
        m_commandMode = false;
        m_currentCmd.clear();
        setResults({}, m_settings->showAllAppsWhenSearchEmpty() ? m_launcher->search({}) : QList<AppInfo>{});
        updateCommandBar();
        m_pinnedPanel->setVisible(m_launcher->hasPinnedApps()
                                  && m_searchEdit->text().isEmpty() && !m_commandMode);
        scheduleResultsLayout();
        return;
    }

    m_hostedPluginId = m_host->hostedPluginId();
    const PluginDescriptor *descriptor = m_pluginManager->descriptor(m_hostedPluginId);
    m_titleLabel->setText(descriptor && !descriptor->description.isEmpty() ? descriptor->description : command);
    if (m_stack->currentIndex() == HostPage) return;
    m_stack->setCurrentIndex(HostPage);
    m_searchDebounce->stop();
    m_activeQueryId = 0;
    m_pluginManager->cancelQuery();
    applyHostHeight();
}

void MainWindow::applyHostHeight()
{
    // 承载功能时保留启动器宽度：功能界面填满可用区域，窗口不会被内容提示宽度压窄。
    // 高度至少留出默认窗口高度，功能界面才有足够的纵向空间。
    const int target = qMax(height(), DefaultWindowHeight);
    if (height() != target) resize(width(), target);
}

bool MainWindow::openHosted(const PluginInvocation &invocation)
{
    if (!m_host->open(invocation)) return false;
    showAndActivate();
    if (QWidget *view = m_host->hostedView()) view->setFocus();
    return true;
}

void MainWindow::moveSelection(int delta)
{
    if (m_searchEdit->text() != m_lastSearchText) performSearch();
    if (m_resultsModel->rowCount() == 0) return;
    int row = m_resultsList->currentIndex().row();
    if (row < 0) row = 0;
    if (delta > 0 && row >= m_resultsModel->rowCount() - 1 && m_resultsModel->hasMore()) {
        m_resultsModel->fetchNextBatch();
    }
    row = qBound(0, row + delta, m_resultsModel->rowCount() - 1);
    m_resultsList->setCurrentIndex(m_resultsModel->index(row, 0));
}

QString MainWindow::searchUrl(const QString &query) const
{
    const QString encoded = QUrl::toPercentEncoding(query);
    const QString engine = m_settings->searchEngine();
    if (engine == QStringLiteral("Google")) return QStringLiteral("https://www.google.com/search?q=%1").arg(encoded);
    if (engine == QStringLiteral("Baidu")) return QStringLiteral("https://www.baidu.com/s?wd=%1").arg(encoded);
    if (engine == QStringLiteral("DuckDuckGo")) return QStringLiteral("https://duckduckgo.com/?q=%1").arg(encoded);
    if (engine == QStringLiteral("File Search")) return QString();
    return QStringLiteral("https://www.bing.com/search?q=%1").arg(encoded);
}

void MainWindow::commandParts(QString *command, QString *args) const
{
    if (command) command->clear();
    if (args) args->clear();

    const QString text = m_searchEdit->text();
    const QString trimmed = text.trimmed();
    const int firstSpace = text.indexOf(QLatin1Char(' '));
    if (firstSpace > 0) {
        const QString candidate = text.left(firstSpace).trimmed();
        if (m_pluginManager->hasCommand(candidate)) {
            if (command) *command = candidate;
            if (args) *args = text.mid(firstSpace + 1);
        }
        return;
    }

    if (!trimmed.isEmpty() && m_pluginManager->hasCommand(trimmed)) {
        if (command) *command = trimmed;
    }
}

void MainWindow::setResults(const QVariantList &results, const QList<AppInfo> &apps)
{
    m_resultsModel->setResults(results, apps);
    if (m_resultsModel->rowCount() > 0) m_resultsList->setCurrentIndex(m_resultsModel->index(0, 0));
}

void MainWindow::updateResultsLayout()
{
    m_resultsLayoutPending = false;
    // 承载功能时窗口尺寸由功能决定，结果区不参与高度计算。
    if (m_stack->currentIndex() != SearchPage) return;

    // 先折叠结果区，得到不受结果数量影响的稳定基础高度。
    m_resultsList->hide();
    m_resultsList->setFixedHeight(0);
    m_resultsList->updateGeometry();
    if (QWidget *content = m_resultsList->parentWidget()) content->updateGeometry();
    layout()->activate();
    // 基础高度只按搜索页算：堆叠里还留着承载页（设置、功能界面），
    // 它的尺寸提示比搜索页高得多，直接用整个窗口的尺寸提示会把基础高度算大，
    // 回到搜索页时多出来的空间全被输入框吃掉，输入框被撑成一大片空白。
    m_resultsBaseHeight = m_titleBar->sizeHint().height() + m_searchPage->sizeHint().height();

    const int resultsHeight = resultsHeightForWindow(m_resultsMaximumWindowHeight);
    if (resultsHeight > 0) {
        m_resultsList->setFixedHeight(resultsHeight);
        m_resultsList->show();
    }

    layout()->activate();
    const int targetHeight = m_resultsBaseHeight + resultsHeight;
    if (height() != targetHeight) resize(width(), targetHeight);
}

int MainWindow::resultsHeightForWindow(int windowHeight) const
{
    const int count = m_resultsModel->rowCount();
    if (count == 0) return 0;

    const int rowHeight = qMax(1, m_resultsList->sizeHintForIndex(m_resultsModel->index(0, 0)).height());
    const int contentHeight = rowHeight * count + m_resultsList->frameWidth() * 2 + ResultsExtraHeight;
    const int availableHeight = qMax(rowHeight, windowHeight - m_resultsBaseHeight);
    return qMin(contentHeight, availableHeight);
}

void MainWindow::scheduleResultsLayout()
{
    if (m_resultsLayoutPending) return;
    m_resultsLayoutPending = true;
    QTimer::singleShot(0, this, &MainWindow::updateResultsLayout);
}

void MainWindow::applyTaskbarVisibility()
{
    const bool wasVisible = isVisible();
    setWindowFlag(Qt::Tool, !m_settings->showInTaskbar());
    if (wasVisible) show();
}

QVariantMap MainWindow::currentItemData() const
{
    const QModelIndex index = m_resultsList->currentIndex();
    return index.isValid() ? index.data(Qt::UserRole).toMap() : QVariantMap();
}

void MainWindow::rebuildPinnedApps()
{
    while (QLayoutItem *item = m_pinnedLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QVariantList pins = m_launcher->pinnedApps();
    if (pins.isEmpty()) {
        m_pinnedPanel->hide();
        scheduleResultsLayout();
        return;
    }

    auto *title = new QLabel(tr("Pinned"));
    title->setObjectName(QStringLiteral("muted"));
    m_pinnedLayout->addWidget(title);
    for (const QVariant &value : pins) {
        const QVariantMap pin = value.toMap();
        auto *button = new QPushButton(pin.value(QStringLiteral("name")).toString());
        button->setObjectName(QStringLiteral("pinnedAppButton"));
        const QString icon = pin.value(QStringLiteral("icon")).toString();
        if (!icon.isEmpty()) button->setIcon(QIcon(icon));
        button->setIconSize(QSize(24, 24));
        const QString path = pin.value(QStringLiteral("path")).toString();
        connect(button, &QPushButton::clicked, this, [this, path]() { launchPath(path); });
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QPushButton::customContextMenuRequested, this, [this, button, path](const QPoint &pos) {
            QMenu menu(this);
            QAction *unpinAction = menu.addAction(tr("Unpin from Start"));
            if (menu.exec(button->mapToGlobal(pos)) == unpinAction) {
                m_launcher->unpinApp(path);
            }
        });
        m_pinnedLayout->addWidget(button);
    }
    m_pinnedLayout->addStretch();
    const bool showPins = m_launcher->hasPinnedApps() && m_searchEdit->text().isEmpty() && !m_commandMode;
    m_pinnedPanel->setVisible(showPins);
    scheduleResultsLayout();
}

bool MainWindow::openApp(const QString &command)
{
    return openApp(command, QString());
}

bool MainWindow::openApp(const QString &command, const QString &args)
{
    return openHosted(m_pluginManager->invocation(command, args));
}

void MainWindow::activateCommand(const QString &command)
{
    if (!m_pluginManager->isEnabled(command)) return;
    const PluginCommand *descriptor = m_pluginManager->commandDescriptor(command);
    // 快捷键直达：能直接执行或打开界面的命令不先经过启动器输入框。
    if (descriptor->directActivation || descriptor->presentation == PluginPresentation::Overlay) {
        applyExecutionResult(m_pluginManager->invocation(command, {}, PluginInvocation::Source::Hotkey),
                             m_pluginManager->invoke(command, {}, PluginInvocation::Source::Hotkey));
        return;
    }
    if (m_pluginManager->launchModeForCommand(command, QString()) != IPlugin::LaunchMode::List) {
        // 有自己界面的功能直接承载在启动器窗口里。
        if (!openApp(command)) {
            QMessageBox::warning(this, tr("Action failed"),
                                 tr("The selected item could not be opened or executed."));
        }
        return;
    }
    showAndActivate();
    m_searchEdit->setText(command + QStringLiteral(" "));
    performSearch();
}

void MainWindow::applyExecutionResult(const PluginInvocation &call, const PluginExecutionResult &result)
{
    if (result.status == PluginExecutionResult::Status::Pending) return;
    if (result.status == PluginExecutionResult::Status::Failed) {
        QMessageBox::warning(this, tr("Action failed"), result.error.isEmpty()
            ? tr("The selected item could not be opened or executed.") : result.error);
        return;
    }
    if (result.hostAction == PluginExecutionResult::HostAction::Hide) requestHide();
    else if (result.hostAction == PluginExecutionResult::HostAction::OpenView) {
        const PluginCommand *command = m_pluginManager->commandDescriptor(call.keyword);
        if (command && command->presentation == PluginPresentation::Overlay) {
            // 截屏覆盖层必须先把启动器藏起来，否则画面里会带上 TypeGo 自己。
            hide();
            if (!m_host->open(call)) {
                QMessageBox::warning(this, tr("Action failed"),
                    tr("The selected item could not be opened or executed."));
            }
            return;
        }
        if (!openHosted(call)) {
            QMessageBox::warning(this, tr("Action failed"), tr("The selected item could not be opened or executed."));
        }
    }
}

void MainWindow::updateCommandBar()
{
    if (!m_commandMode) {
        m_commandLabel->hide();
        return;
    }
    const QString desc = m_pluginManager->commandDescription(m_currentCmd);
    m_commandLabel->setText(desc.isEmpty() ? tr("%1 | Unknown command").arg(m_currentCmd) : tr("%1 | %2").arg(m_currentCmd, desc));
    m_commandLabel->show();
}

FloatIcon::FloatIcon(Settings *settings, ThemeManager *themeManager, MainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_themeManager(themeManager)
    , m_mainWindow(mainWindow)
    , m_icon(QStringLiteral(":/assets/icon.png"))
{
    setProperty("skipWindowMaterial", true);
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setAutoFillBackground(false);
    setToolTip(tr("Left-click to show or hide TypeGo, right-click for the menu"));
    resize(52, 52);
    updateIconCache();
    connect(m_themeManager, &ThemeManager::paletteChanged, this, [this]() {
        updateIconCache();
        update();
    });
}

void FloatIcon::updateIconCache()
{
    const qreal dpr = devicePixelRatioF();
    const QSize logicalSize = size();
    const QSize physicalSize = (QSizeF(logicalSize) * dpr).toSize();
    if (physicalSize.isEmpty()) return;
    if (!m_iconCache.isNull()
        && m_iconCacheDpr == dpr
        && m_iconCache.deviceIndependentSize().toSize() == logicalSize) {
        return;
    }

    m_iconCacheDpr = dpr;

    QImage image(physicalSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter cachePainter(&image);
    cachePainter.scale(dpr, dpr);
    cachePainter.setRenderHint(QPainter::Antialiasing, true);
    cachePainter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    cachePainter.setRenderHint(QPainter::LosslessImageRendering, true);

    const QRectF iconBounds = iconRect();
    const QPointF center = iconBounds.center();
    const qreal radius = iconBounds.width() / 2.0;
    for (int i = 3; i >= 1; --i) {
        const qreal spread = i * 0.9;
        const int alpha = 6 + (3 - i) * 5;
        cachePainter.setPen(Qt::NoPen);
        cachePainter.setBrush(QColor(0, 0, 0, alpha));
        cachePainter.drawEllipse(center + QPointF(0, 2.0),
                                 radius + spread,
                                 radius + spread);
    }

    cachePainter.end();

    const QRect iconPhysical = QRectF(iconBounds.topLeft() * dpr, iconBounds.size() * dpr).toAlignedRect();
    QImage iconImage = m_icon.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied)
                           .scaled(iconPhysical.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    if (!iconImage.isNull()) {
        const QRect crop((iconImage.width() - iconPhysical.width()) / 2,
                         (iconImage.height() - iconPhysical.height()) / 2,
                         iconPhysical.width(),
                         iconPhysical.height());
        iconImage = iconImage.copy(crop);

        QImage mask(iconPhysical.size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        QPainter maskPainter(&mask);
        maskPainter.setRenderHint(QPainter::Antialiasing, true);
        maskPainter.setPen(Qt::NoPen);
        maskPainter.setBrush(Qt::white);
        const qreal inset = 0.75 * dpr;
        maskPainter.drawEllipse(QRectF(mask.rect()).adjusted(inset, inset, -inset, -inset));
        maskPainter.end();

        QPainter iconPainter(&iconImage);
        iconPainter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        iconPainter.drawImage(0, 0, mask);
        iconPainter.end();

        QPainter imagePainter(&image);
        imagePainter.drawImage(iconPhysical.topLeft(), iconImage);
    }

    m_iconCache = QPixmap::fromImage(image);
    m_iconCache.setDevicePixelRatio(dpr);
}

QRectF FloatIcon::iconRect() const
{
    return QRectF(rect()).adjusted(4.0, 4.0, -4.0, -5.0);
}

void FloatIcon::paintEvent(QPaintEvent *)
{
    updateIconCache();
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(QPointF(0, 0), m_iconCache);
}

void FloatIcon::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        m_pressGlobalPos = event->globalPosition().toPoint();
        m_dragging = false;
    }
}

void FloatIcon::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton) {
        const QPoint globalPos = event->globalPosition().toPoint();
        // 超过系统拖动阈值才算拖动，否则手抖会让单击失效。
        if (!m_dragging && (globalPos - m_pressGlobalPos).manhattanLength() <= QApplication::startDragDistance()) {
            return;
        }
        m_dragging = true;
        move(globalPos - m_dragOffset);
    }
}

void FloatIcon::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        QMenu menu(this);
        QAction *showAction = menu.addAction(m_mainWindow && m_mainWindow->isVisible() ? tr("Hide main window") : tr("Show main window"));
        menu.addSeparator();
        QAction *hideIconAction = menu.addAction(tr("Hide float icon"));
        QAction *selected = menu.exec(event->globalPosition().toPoint());
        if (selected == showAction && m_mainWindow) {
            if (m_mainWindow->isVisible()) {
                m_mainWindow->requestHide();
            } else if (auto *main = qobject_cast<MainWindow *>(m_mainWindow)) {
                main->showAndActivate();
            }
        } else if (selected == hideIconAction) {
            m_settings->setShowFloatIcon(false);
        }
        return;
    }
    if (event->button() != Qt::LeftButton) return;
    m_settings->setFloatIconPos(pos());
    if (!m_dragging && m_mainWindow) {
        if (m_mainWindow->isVisible()) {
            m_mainWindow->requestHide();
        } else if (auto *main = qobject_cast<MainWindow *>(m_mainWindow)) {
            main->showAndActivate();
        }
    }
}

