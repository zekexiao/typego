#pragma once

#include <QFrame>
#include <QIcon>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QStyledItemDelegate>
#include <QWidget>
#include <QVariantList>
#include <QVariantMap>
#include "TitleBarButton.h"
#include "plugins/PluginTypes.h"
#include "utils/ReleaseParser.h"
#include "utils/UpdateCheckGate.h"

class AppLauncher;
class AppHost;
class PluginManager;
class Settings;
class ThemeManager;
class Updater;
class UpdateDialog;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QStackedWidget;
class ResultListModel;
class QHBoxLayout;
class QProgressDialog;
class QResizeEvent;
class QTimer;
class QShortcut;

// 自绘圆形管理入口，确保悬浮背景不受按钮样式影响。
class ManagementIcon final : public QWidget {
    Q_OBJECT
public:
    explicit ManagementIcon(QWidget *parent = nullptr);

signals:
    void clicked();

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QIcon m_icon;
    bool m_hovered = false;
    bool m_pressed = false;
};

// 搜索结果列表的自绘项代理：标题/副标题分层、悬停和选中反馈、长文本省略。
class ResultItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit ResultItemDelegate(ThemeManager *themeManager, QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    ThemeManager *m_themeManager;
};

// 使用独立命令标签和参数输入框实现 token 输入。
class CommandLineEdit final : public QFrame {
    Q_OBJECT
public:
    explicit CommandLineEdit(QWidget *parent = nullptr);

    void setCommands(const QStringList &commands);
    void setPlaceholderText(const QString &text);
    QString text() const;
    void setText(const QString &text);
    QLineEdit *editor() const;

signals:
    void managementRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setToken(const QString &command, const QString &arguments);
    void clearToken(const QString &value);
    void setFocused(bool focused);

    QLabel *m_badge;
    QLineEdit *m_editor;
    ManagementIcon *m_managementIcon;
    QSet<QString> m_commands;
    QString m_command;
    QString m_defaultPlaceholder;
    bool m_updating = false;
};

// 管理应用主界面、搜索结果和插件视图。
class MainWindow : public QWidget {
    Q_OBJECT
public:
    MainWindow(AppLauncher *launcher,
               PluginManager *pluginManager,
               AppHost *host,
               Settings *settings,
               Updater *updater,
               ThemeManager *themeManager,
               QWidget *parent = nullptr);
    ~MainWindow() override;

public slots:
    // 在启动器窗口内承载某个功能界面（功能不再另开顶层窗口）。
    bool openApp(const QString &command);
    bool openApp(const QString &command, const QString &args);
    void activateCommand(const QString &command);
    void showAndActivate();
    void requestHide();

protected:
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void performSearch();
    void launchCurrent();
    void moveSelection(int delta);

private:
    friend class UiSnapshotRunner;
    // 堆叠页面：0 是搜索结果页，1 是功能承载页。
    enum Page { SearchPage = 0, HostPage = 1 };

    // Esc 分层退出：设置子页 -> 功能界面 -> 清空输入 -> 隐藏窗口。
    void handleEscape();
    // 承载区内容变化后同步页面、标题栏和窗口尺寸。
    void applyHostState();
    // 承载功能时保留启动器宽度，只保证高度足够放下功能界面。
    void applyHostHeight();
    // 在承载区打开功能界面并把启动器拉到前台。
    bool openHosted(const PluginInvocation &invocation);

    QString searchUrl(const QString &query) const;
    void commandParts(QString *command, QString *args) const;
    void setResults(const QVariantList &results);
    QVariantMap currentItemData() const;
    void rebuildPinnedApps();
    void applyExecutionResult(const PluginInvocation &invocation, const PluginExecutionResult &result);
    void updateCommandBar();
    void updateResultsLayout();
    void scheduleResultsLayout();
    void applyTaskbarVisibility();
    // 展示新版本提示。同一时间只保留一个更新弹窗，自动检查与手动检查不会叠出两个窗口。
    void showUpdateDialog(const ReleaseParser::Result &result, UpdateCheckGate::Mode mode);
    QVariantList queryFiles(const QString &query);
    void launchPath(const QString &path);
    int resultsHeightForWindow(int windowHeight) const;

    AppLauncher *m_launcher;
    PluginManager *m_pluginManager;
    AppHost *m_host;
    Settings *m_settings;
    Updater *m_updater;
    ThemeManager *m_themeManager;

    CommandLineEdit *m_searchEdit;
    QWidget *m_titleBar = nullptr;
    QLabel *m_titleLabel = nullptr;
    TitleBarIconButton *m_backButton = nullptr;
    QPushButton *m_settingsButton = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_searchPage = nullptr;
    QLabel *m_commandLabel;
    QWidget *m_pinnedPanel;
    QHBoxLayout *m_pinnedLayout;
    QListView *m_resultsList;
    ResultListModel *m_resultsModel;
    QList<QShortcut *> m_resultShortcuts;
    QProgressDialog *m_downloadDialog = nullptr;
    QPointer<UpdateDialog> m_updateDialog;
    // 已经提示过的版本：自动检查不再重复打扰，手动检查仍然会再次展示。
    QString m_announcedUpdateVersion;
    QTimer *m_searchDebounce;
    QString m_lastSearchText;
    quint64 m_activeQueryId = 0;
    // 正在承载的功能 ID，用于标题栏显示功能名称。
    QString m_hostedPluginId;

    QVariantList m_results;
    bool m_commandMode = false;
    QString m_currentCmd;
    int m_resultsMaximumWindowHeight = 560;
    int m_resultsBaseHeight = 0;
    bool m_resultsLayoutPending = false;
    bool m_titleBarDragging = false;
    QPoint m_titleBarDragGlobalPos;
    QPoint m_titleBarDragWindowPos;
};

// 提供可拖动的悬浮入口图标。
class FloatIcon : public QWidget {
    Q_OBJECT
public:
    FloatIcon(Settings *settings, ThemeManager *themeManager, MainWindow *mainWindow, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void updateIconCache();
    QRectF iconRect() const;

    Settings *m_settings;
    ThemeManager *m_themeManager;
    MainWindow *m_mainWindow;
    QPixmap m_icon;
    QPixmap m_iconCache;
    qreal m_iconCacheDpr = 0.0;
    QPoint m_dragOffset;
    QPoint m_pressGlobalPos;
    bool m_dragging = false;
};
