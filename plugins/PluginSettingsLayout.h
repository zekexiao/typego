#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QSizePolicy>
#include <QVBoxLayout>

// 插件设置界面的公共排版件。
// 沿用设置页的对象名（settingsGroup / settingsRow / settingLabel / section），
// 样式表里已有的规则直接生效，插件设置弹窗和全局设置页看起来是同一套东西。
namespace PluginSettingsLayout {

// 分组标题：放在卡片上方，和设置页的分节标题一个样式。
inline QLabel *createSection(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("section"));
    return label;
}

// 分组卡片：返回卡片和卡片内的布局，标题由调用方用 createSection 放在卡片上方。
inline QFrame *createGroup(QWidget *parent, QVBoxLayout **content)
{
    auto *group = new QFrame(parent);
    group->setObjectName(QStringLiteral("settingsGroup"));
    auto *groupLayout = new QVBoxLayout(group);
    groupLayout->setContentsMargins(16, 10, 16, 12);
    groupLayout->setSpacing(0);
    if (content) *content = groupLayout;
    return group;
}

// 行：左边说明，右边控件。控件不跟着拉伸，宽度由控件自己定。
inline void addRow(QWidget *group, QLabel *label, QWidget *control)
{
    auto *row = new QWidget(group);
    row->setObjectName(QStringLiteral("settingsRow"));
    row->setMinimumHeight(40);
    auto *rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(12);
    rowLayout->addWidget(label, 1);
    rowLayout->addWidget(control, 0, Qt::AlignVCenter);
    group->layout()->addWidget(row);
}

// 说明文字加控件：文字同时作为控件的无障碍名称。
inline void addRow(QWidget *group, const QString &text, QWidget *control)
{
    auto *label = new QLabel(text, group);
    label->setObjectName(QStringLiteral("settingLabel"));
    label->setBuddy(control);
    control->setAccessibleName(text);
    addRow(group, label, control);
}

// 卡片内的分隔线：把上下两行设置分开。
inline void addDivider(QWidget *group)
{
    auto *divider = new QFrame(group);
    divider->setObjectName(QStringLiteral("settingsDivider"));
    divider->setFixedHeight(1);
    divider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    group->layout()->addWidget(divider);
}

} // namespace PluginSettingsLayout
