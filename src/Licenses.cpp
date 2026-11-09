#include "Licenses.h"

#include <QtGlobal>

const QList<LicenseComponent> &licenseComponents()
{
    // 版本号与 third_party 里的模块保持一致，升级 submodule 时同步修改：
    // 这里的值直接显示在界面上，不能靠运行时探测（探测需要把各库都链进来）。
    static const QList<LicenseComponent> components{
        {QStringLiteral("Qt"), QStringLiteral(QT_VERSION_STR),
         QStringLiteral("LGPL-3.0 / GPL-3.0"), QStringLiteral("https://www.qt.io"),
         {{QStringLiteral("LGPL-3.0"), QStringLiteral(":/licenses/lgpl-3.0.txt")},
          // LGPLv3 以 GPLv3 为基础，两段文本一起给出才能完整说明条款。
          {QStringLiteral("GPL-3.0"), QStringLiteral(":/licenses/gpl-3.0.txt")}}},
        {QStringLiteral("QWindowKit"), QStringLiteral("1.5.1"),
         QStringLiteral("Apache-2.0"), QStringLiteral("https://github.com/stdware/qwindowkit"),
         {{QStringLiteral("Apache-2.0"), QStringLiteral(":/licenses/apache-2.0.txt")}}},
        {QStringLiteral("QHotkey"), QStringLiteral("1.5.0"),
         QStringLiteral("BSD-3-Clause"), QStringLiteral("https://github.com/Skycoder42/QHotkey"),
         {{QStringLiteral("BSD-3-Clause"), QStringLiteral(":/licenses/qhotkey-bsd-3.txt")}}},
        {QStringLiteral("SingleApplication"), QStringLiteral("3.6.0"),
         QStringLiteral("MIT"), QStringLiteral("https://github.com/itay-grudev/SingleApplication"),
         {{QStringLiteral("MIT"), QStringLiteral(":/licenses/singleapplication-mit.txt")}}},
        {QStringLiteral("spdlog"), QStringLiteral("1.17.0"),
         QStringLiteral("MIT"), QStringLiteral("https://github.com/gabime/spdlog"),
         {{QStringLiteral("MIT"), QStringLiteral(":/licenses/spdlog-mit.txt")}}},
        // spdlog 自带一份 fmt，随静态库一起编进程序，独立列出以免漏掉版权声明。
        {QStringLiteral("{fmt}"), QStringLiteral("12.1.0"),
         QStringLiteral("MIT"), QStringLiteral("https://github.com/fmtlib/fmt"),
         {{QStringLiteral("MIT"), QStringLiteral(":/licenses/fmt-mit.txt")}}},
        {QStringLiteral("yyjson"), QStringLiteral("0.13.0"),
         QStringLiteral("MIT"), QStringLiteral("https://github.com/ibireme/yyjson"),
         {{QStringLiteral("MIT"), QStringLiteral(":/licenses/yyjson-mit.txt")}}},
        // Everything64.dll 随安装包分发，只在 Windows 上用于文件搜索。
        {QStringLiteral("Everything SDK"), QString(),
         QStringLiteral("MIT"), QStringLiteral("https://www.voidtools.com/support/everything/sdk/"),
         {{QStringLiteral("MIT"), QStringLiteral(":/licenses/everything-sdk-mit.txt")}}},
    };
    return components;
}