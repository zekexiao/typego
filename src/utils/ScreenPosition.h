#pragma once
#include <QList>
#include <QRect>
#include <QSize>

namespace ScreenPosition {
// 屏幕列表首项为主屏；已有负坐标同样是合法位置。
QPoint restore(const QPoint &saved, bool hasSaved, const QSize &size, const QList<QRect> &screens);
// 恢复独立应用窗口的几何：保存的位置失效时拉回最近的屏幕，尺寸不超过目标屏幕。
QRect restoreRect(const QRect &saved, bool hasSaved, const QSize &fallbackSize, const QList<QRect> &screens);
}
