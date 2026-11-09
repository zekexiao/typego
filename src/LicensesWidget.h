#pragma once

class QWidget;

// 「关于」页里的开源许可视图：左边是组件清单，右边是对应许可全文。
// 只构造内容部件，外层窗口交给 PluginSettingsDialog，
// 这样许可弹窗和插件设置弹窗共用同一套无边框标题栏与磨砂底。
QWidget *createLicensesWidget();
