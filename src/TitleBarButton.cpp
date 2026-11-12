#include "TitleBarButton.h"

#include "ThemeManager.h"

#include <QPainter>
#include <QPainterPath>

TitleBarIconButton::TitleBarIconButton(Glyph glyph, ThemeManager *themeManager, QWidget *parent)
    : QPushButton(parent)
    , m_glyph(glyph)
    , m_themeManager(themeManager)
{
    setFlat(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setFixedSize(32, 32);
    // 图标随主题重绘，悬停换色不走样式表。
    if (themeManager) {
        connect(themeManager, &ThemeManager::paletteChanged, this, qOverload<>(&QWidget::update));
    }
}

void TitleBarIconButton::paintEvent(QPaintEvent *event)
{
    // 先让样式表画热区底色，再叠加矢量图标。
    QPushButton::paintEvent(event);

    const bool active = underMouse() || isDown();
    QColor color = m_themeManager ? m_themeManager->textSecondary()
                                  : palette().color(QPalette::WindowText);
    if (active) {
        const bool danger = m_glyph == Glyph::Close && m_themeManager;
        color = danger ? m_themeManager->closeButtonHover()
                       : (m_themeManager ? m_themeManager->text() : color);
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(color, 1.4);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    // 图标统一按 11px 围径绘制，与 13px 字号的视觉重量相当。
    const QPointF center = QRectF(rect()).center();
    const qreal r = 5.0;

    switch (m_glyph) {
    case Glyph::Close:
        painter.drawLine(QPointF(center.x() - r, center.y() - r), QPointF(center.x() + r, center.y() + r));
        painter.drawLine(QPointF(center.x() - r, center.y() + r), QPointF(center.x() + r, center.y() - r));
        break;
    case Glyph::Minimize:
        painter.drawLine(QPointF(center.x() - r, center.y()), QPointF(center.x() + r, center.y()));
        break;
    case Glyph::Back: {
        // 左向折角：两段直线构成箭头，线宽与关闭键一致。
        QPainterPath chevron;
        chevron.moveTo(center.x() + 2.0, center.y() - r);
        chevron.lineTo(center.x() - 3.0, center.y());
        chevron.lineTo(center.x() + 2.0, center.y() + r);
        painter.drawPath(chevron);
        break;
    }
    }
}
