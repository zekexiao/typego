#pragma once

#include <QDialog>

class QLabel;
class QScrollArea;
class ThemeManager;

// 插件设置弹窗：无边框 + 自绘标题栏，接入系统材质做出磨砂底，
// 外观与主窗口保持一致。
class PluginSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    // content 由调用方创建，这里接管所有权并放进弹窗主体。
    PluginSettingsDialog(const QString &title, QWidget *content, ThemeManager *themeManager,
                         QWidget *parent = nullptr);

    // 底部提示：说明设置项是即时生效还是要另行保存。
    void setHint(const QString &text);

    // 插件设置窗口标题：插件名加「设置」。
    static QString settingsTitle(const QString &pluginName);

protected:
    void showEvent(QShowEvent *event) override;

private:
    QScrollArea *m_scroll = nullptr;
    QLabel *m_hint = nullptr;
    // 首次显示时才定位，窗口尺寸此时才最终确定。
    bool m_positioned = false;
};
