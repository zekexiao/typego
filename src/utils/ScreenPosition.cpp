#include "ScreenPosition.h"

namespace {
// 就近选择屏幕：副屏拔掉后窗口落到剩下的某块屏幕上，而不是停在不可见区域。
QRect nearestScreen(const QPoint &point, const QList<QRect> &screens)
{
    QRect best = screens.first();
    qint64 bestDistance = -1;
    for (const QRect &screen : screens) {
        const QPoint delta = screen.center() - point;
        const qint64 distance = qint64(delta.x()) * delta.x() + qint64(delta.y()) * delta.y();
        if (bestDistance < 0 || distance < bestDistance) {
            bestDistance = distance;
            best = screen;
        }
    }
    return best;
}
} // namespace

QPoint ScreenPosition::restore(const QPoint &saved, bool hasSaved, const QSize &size, const QList<QRect> &screens)
{
    if (screens.isEmpty()) return saved;
    auto clamp = [&](const QPoint &point, const QRect &screen) {
        return QPoint(qBound(screen.left(), point.x(), qMax(screen.left(), screen.right() - size.width() + 1)),
                      qBound(screen.top(), point.y(), qMax(screen.top(), screen.bottom() - size.height() + 1)));
    };
    if (hasSaved) {
        const QRect icon(saved, size);
        for (const QRect &screen : screens) if (screen.contains(icon)) return saved;
        for (const QRect &screen : screens) if (screen.intersects(icon)) return clamp(saved, screen);
    }
    const QRect &primary = screens.first();
    return clamp(QPoint(primary.right() - size.width() - 8, primary.bottom() - size.height() - 8), primary);
}

QRect ScreenPosition::restoreRect(const QRect &saved, bool hasSaved, const QSize &fallbackSize,
                                  const QList<QRect> &screens)
{
    const bool usable = hasSaved && saved.width() > 0 && saved.height() > 0;
    if (screens.isEmpty()) return usable ? saved : QRect(QPoint(0, 0), fallbackSize);

    const QRect screen = nearestScreen(usable ? saved.center() : screens.first().center(), screens);
    // 尺寸不超过目标屏幕并留出边距，窗口不会被任务栏或屏幕边缘裁掉。
    const QSize maximum(qMax(320, screen.width() - 32), qMax(240, screen.height() - 32));
    const QSize size = (usable ? saved.size() : fallbackSize).boundedTo(maximum);
    if (!usable) {
        return QRect(screen.center() - QPoint(size.width() / 2, size.height() / 2), size);
    }
    const int x = qBound(screen.left(), saved.left(), qMax(screen.left(), screen.right() - size.width() + 1));
    const int y = qBound(screen.top(), saved.top(), qMax(screen.top(), screen.bottom() - size.height() + 1));
    return QRect(QPoint(x, y), size);
}
