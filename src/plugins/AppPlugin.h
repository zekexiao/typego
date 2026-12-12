#pragma once

#include "IPlugin.h"
#include "../AppLauncher.h"

/**
 * @brief 应用搜索插件
 *
 * 命令: app
 * 示例: app vscode
 */
class AppPlugin : public IPlugin {
    Q_OBJECT
public:
    explicit AppPlugin(AppLauncher *launcher, QObject *parent = nullptr);

    QString command() const override { return QStringLiteral("app"); }
    QString description() const override { return tr("Search and launch applications"); }
    QVariantList query(const QString &args) override;
    PluginQueryResult query(const PluginQueryRequest &request) override;
    PluginExecutionResult execute(const PluginInvocation &invocation) override;

private:
    QVariantList queryApps(const QString &args, qsizetype limit);
    AppLauncher *m_launcher;
};
