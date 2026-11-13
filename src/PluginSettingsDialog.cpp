#include "PluginSettingsDialog.h"
#include "TitleBarButton.h"

#include <QApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QStyle>
#include <QVBoxLayout>
#include <QWKWidgets/widgetwindowagent.h>

namespace {
// 弹窗宽度跟着内容走，但有上下限：太窄放不下表单，太宽一行文字会拉得太长。
constexpr int ContentMinWidth = 380;
constexpr int ContentMaxWidth = 520;
// 内容区最高高度：超过就滚动，弹窗不会顶出屏幕。
constexpr int ContentMaxHeight = 420;
constexpr int TitleBarHeight = 36;
// 内容四周留白，和主窗口的内容区保持一致的疏密。
const QMargins BodyMargins(16, 12, 16, 14);
} // namespace

PluginSettingsDialog::PluginSettingsDialog(const QString &title, QWidget *content,
                                           ThemeManager *themeManager, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("pluginSettingsDialog"));
    setWindowTitle(title);
    setModal(true);
    // 接入 DWM 材质：磨砂由系统在窗口背后合成，窗口自身只画一层淡色。
    // ThemeManager 看到 useWindowMaterial 才会给窗口挂上材质并打开 frostedWindow。
    setProperty("useWindowMaterial", true);
    setAttribute(Qt::WA_DontCreateNativeAncestors);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // 无边框窗口交给 QWindowKit 接管：标题栏负责拖动，关闭键按系统按钮处理。
    auto *windowAgent = new QWK::WidgetWindowAgent(this);
    windowAgent->setup(this);

    auto *titleBar = new QWidget(this);
    titleBar->setObjectName(QStringLiteral("windowTitleBar"));
    titleBar->setFixedHeight(TitleBarHeight);
    auto *titleLayout = new QHBoxLayout(titleBar);
    // 关闭键贴着窗口右边缘，和系统标题栏的观感一致；左边留 12px 让标题不贴边。
    titleLayout->setContentsMargins(12, 0, 0, 0);
    auto *titleLabel = new QLabel(title, titleBar);
    titleLabel->setObjectName(QStringLiteral("windowTitle"));
    titleLayout->addWidget(titleLabel);
    titleLayout->addStretch();
    auto *closeIconButton = new TitleBarIconButton(TitleBarIconButton::Glyph::Close, themeManager, titleBar);
    closeIconButton->setObjectName(QStringLiteral("windowCloseButton"));
    closeIconButton->setToolTip(tr("Close"));
    closeIconButton->setAccessibleName(tr("Close"));
    titleLayout->addWidget(closeIconButton);
    windowAgent->setTitleBar(titleBar);
    windowAgent->setSystemButton(QWK::WindowAgentBase::Close, closeIconButton);
    windowAgent->setHitTestVisible(closeIconButton, true);
    connect(closeIconButton, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(titleBar);

    // 内容放进滚动区：设置项多时超出部分滚动，弹窗不会顶出屏幕。
    // 内容外面再套一层：滚动区管滚动，这一层管留白。
    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("pluginSettingsScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(m_scroll);
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(BodyMargins);
    bodyLayout->setSpacing(0);

    int contentWidth = ContentMinWidth;
    int contentHeight = 0;
    if (content) {
        content->setParent(body);
        // 宽度按内容自身给出：一条短标签不该撑出一扇大窗。
        content->adjustSize();
        contentWidth = qBound(ContentMinWidth, content->sizeHint().width(), ContentMaxWidth);
        content->setMinimumWidth(contentWidth);
        bodyLayout->addWidget(content);
        contentHeight = qMin(content->sizeHint().height(), ContentMaxHeight);
    }

    m_scroll->setWidget(body);
    // 竖向滚动条会占掉一点视口宽度，弹窗要多留出这一条，否则会多出横向滚动条。
    const int scrollBar = QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent);
    const int bodyWidth = contentWidth + BodyMargins.left() + BodyMargins.right();
    body->setMinimumWidth(bodyWidth);
    m_scroll->setMinimumHeight(contentHeight + BodyMargins.top() + BodyMargins.bottom());
    setMinimumWidth(bodyWidth + scrollBar);
    layout->addWidget(m_scroll, 1);

    // 内容与底部之间留一条细线，脚下区域不属于设置项。
    auto *divider = new QFrame(this);
    divider->setObjectName(QStringLiteral("settingsDivider"));
    divider->setFixedHeight(1);
    divider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout->addWidget(divider);

    // 底部放一句提示和关闭按钮。设置项即时生效，这里没有「保存」动作，
    // 按钮保持中性样式，不抢主操作的视觉重量。
    // 用普通按钮而不是 QDialogButtonBox：
    // 标准按钮组会在 LanguageChange 时把文案重置成 Qt 自带英文。
    auto *footer = new QWidget(this);
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(16, 8, 16, 14);
    m_hint = new QLabel(footer);
    m_hint->setObjectName(QStringLiteral("muted"));
    m_hint->hide();
    footerLayout->addWidget(m_hint, 1);
    auto *closeButton = new QPushButton(tr("Close"), footer);
    closeButton->setMinimumWidth(84);
    footerLayout->addWidget(closeButton);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(footer);

    // 窗口尺寸按内容算好：弹窗紧凑地包住设置项，不在四周留大片空白。
    // 调用方另外指定过尺寸时（如许可全文）由调用方说了算。
    resize(bodyWidth, contentHeight + BodyMargins.top() + BodyMargins.bottom()
                        + TitleBarHeight + footer->sizeHint().height());
}

void PluginSettingsDialog::setHint(const QString &text)
{
    m_hint->setText(text);
    m_hint->setVisible(!text.isEmpty());
}

QString PluginSettingsDialog::settingsTitle(const QString &pluginName)
{
    return tr("%1 Settings").arg(pluginName);
}

void PluginSettingsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (m_positioned) return;
    m_positioned = true;

    // 弹窗不越过屏幕可用高度，超出的部分由内容区滚动。
    const int screenHeight = screen() ? screen()->availableGeometry().height() : 0;
    if (screenHeight > 0 && height() > screenHeight * 4 / 5)
        resize(width(), screenHeight * 4 / 5);
    // 居中到父窗口：飘到屏幕中间会让人看不出它属于哪个功能。
    if (QWidget *anchor = parentWidget()) {
        const QRect frame = anchor->frameGeometry();
        move(frame.center() - QPoint(width() / 2, height() / 2));
    }
}
