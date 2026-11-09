#pragma once

#include <QList>
#include <QString>

// 开源组件许可信息：「关于」页的清单和许可全文弹窗共用同一份数据，避免两处名单漂移。
// 只依赖 Qt Core，放在 typego_core 里让单元测试直接校验，不需要构造界面。
struct LicenseText {
    QString title;     // 这段文本对应的许可名称
    QString resource;  // :/licenses 下的许可全文
};

struct LicenseComponent {
    QString name;
    QString version;   // 为空表示不展示版本号
    QString license;   // 界面上的许可简称，例如 "MIT"
    QString url;       // 项目主页
    QList<LicenseText> texts;
};

// 随程序一起分发的开源组件。新增第三方模块时在这里补一条并放入对应的许可全文。
// 返回静态表引用：调用方可能反复读取，没必要每次拷贝整个清单。
const QList<LicenseComponent> &licenseComponents();
