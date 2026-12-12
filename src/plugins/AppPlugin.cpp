#include "AppPlugin.h"
#include <QVariantMap>
#include <limits>
#include <utility>

AppPlugin::AppPlugin(AppLauncher *launcher, QObject *parent)
    : IPlugin(parent)
    , m_launcher(launcher)
{
}

QVariantList AppPlugin::query(const QString &args)
{
    return queryApps(args, std::numeric_limits<qsizetype>::max());
}

PluginQueryResult AppPlugin::query(const PluginQueryRequest &request)
{
    return {request.id, queryApps(request.invocation.arguments, request.limit)};
}

QVariantList AppPlugin::queryApps(const QString &args, qsizetype limit)
{
    if (!m_launcher || limit <= 0) return {};
    const auto apps = m_launcher->search(args);
    const auto count = qMin(limit, apps.size());
    QVariantList results;
    results.reserve(count);
    for (qsizetype i = 0; i < count; ++i) {
        const AppInfo &app = apps.at(i);
        QVariantMap item = app.toMap();
        item.insert(QStringLiteral("action"), QVariantMap{
            {QStringLiteral("type"), QStringLiteral("launch")},
            {QStringLiteral("data"), app.path},
            {QStringLiteral("plugin"), command()}});
        results.append(std::move(item));
    }
    return results;
}

PluginExecutionResult AppPlugin::execute(const PluginInvocation &invocation)
{
    const QString path = m_launcher ? invocation.action.value("data").toString() : QString();
    if (!path.isEmpty() && m_launcher->launch(path)) {
        return {PluginExecutionResult::Status::Succeeded, PluginExecutionResult::HostAction::Hide};
    }
    return {PluginExecutionResult::Status::Failed, PluginExecutionResult::HostAction::Keep};
}

