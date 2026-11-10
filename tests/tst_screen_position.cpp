#include <QtTest>
#include <QTemporaryDir>
#include "utils/ScreenPosition.h"
#include "Settings.h"

class TstScreenPosition : public QObject {
    Q_OBJECT
private slots:
    void preservesNegativeCoordinates()
    {
        const QList<QRect> screens{{0, 0, 1920, 1040}, {-1920, 0, 1920, 1080}, {0, -1080, 1920, 1080}};
        QCOMPARE(ScreenPosition::restore({-1000, 100}, true, {52, 52}, screens), QPoint(-1000, 100));
        QCOMPARE(ScreenPosition::restore({100, -500}, true, {52, 52}, screens), QPoint(100, -500));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings settings(dir.filePath("settings.ini"));
        QVERIFY(!settings.hasFloatIconPos());
        settings.setFloatIconPos({-1, -1});
        QVERIFY(settings.hasFloatIconPos());
        QCOMPARE(settings.floatIconPos(), QPoint(-1, -1));
    }
    void disconnectedScreenAndPartialVisibility()
    {
        const QRect primary(0, 0, 1280, 720);
        const QSize size(52, 52);
        for (const QPoint saved : {QPoint(2500, 100), QPoint(1270, 700), QPoint(-20, 100)}) {
            const QPoint restored = ScreenPosition::restore(saved, true, size, {primary});
            QVERIFY(primary.contains(QRect(restored, size)));
        }
        QVERIFY(primary.contains(QRect(ScreenPosition::restore({}, false, size, {primary}), size)));
        QCOMPARE(ScreenPosition::restore({10, 20}, true, size, {}), QPoint(10, 20));
    }
    // 独立应用窗口：位置失效时拉回可见区域，尺寸不超出目标屏幕。
    void appWindowGeometryStaysVisible()
    {
        const QList<QRect> screens{{0, 0, 1920, 1040}, {1920, 0, 1280, 1024}};
        const QSize fallback(960, 640);
        // 第一屏上的窗口保持不变，位置不被抖动。
        const QRect kept = ScreenPosition::restoreRect(QRect(100, 80, 900, 600), true, fallback, screens);
        QCOMPARE(kept, QRect(100, 80, 900, 600));
        // 副屏拔掉后窗口回到仍存在的屏幕里，不会被裁到屏幕外。
        const QRect rescued = ScreenPosition::restoreRect(QRect(2400, 100, 900, 600), true, fallback, {screens.first()});
        QVERIFY(screens.first().contains(rescued));
        QCOMPARE(rescued.size(), QSize(900, 600));
        // 尺寸超过目标屏幕时收缩到带边距的可用区域，而不是把顶栏推到屏幕外。
        const QRect shrunk = ScreenPosition::restoreRect(QRect(0, 0, 4000, 3000), true, fallback, {screens.first()});
        QVERIFY(screens.first().contains(shrunk));
        QVERIFY(shrunk.width() < screens.first().width());
        // 首次打开没有保存过几何时居中，尺寸为默认值。
        const QRect fresh = ScreenPosition::restoreRect({}, false, fallback, screens);
        QCOMPARE(fresh.size(), fallback);
        QVERIFY(screens.first().contains(fresh));
        // 保存类以命令关键字为键，互不覆盖，也不把无效矩形写进配置。
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings settings(dir.filePath(QStringLiteral("settings.ini")));
        QVERIFY(!settings.hasAppWindowGeometry(QStringLiteral("todo")));
        settings.setAppWindowGeometry(QStringLiteral("todo"), QRect(40, 60, 800, 500));
        settings.setAppWindowGeometry(QStringLiteral("json"), QRect(10, 20, 700, 400));
        settings.setAppWindowGeometry(QStringLiteral("bad"), QRect());
        QVERIFY(!settings.hasAppWindowGeometry(QStringLiteral("bad")));
        QCOMPARE(settings.appWindowGeometry(QStringLiteral("todo")), QRect(40, 60, 800, 500));
        QCOMPARE(settings.appWindowGeometry(QStringLiteral("json")), QRect(10, 20, 700, 400));
    }
};
QTEST_GUILESS_MAIN(TstScreenPosition)
#include "tst_screen_position.moc"
