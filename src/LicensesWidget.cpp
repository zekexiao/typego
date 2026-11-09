#include "LicensesWidget.h"

#include "Licenses.h"

#include <QCoreApplication>
#include <QFile>
#include <QFontDatabase>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QListWidget>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextDocument>

namespace {

// 许可全文一次性读入后缓存：LGPL 与 GPL 两份合计 40 KB 上下，
// 反复点同一条不应该重复从资源里解出文本。
const QString &licenseText(const QString &resource)
{
    static QHash<QString, QString> cache;
    auto cached = cache.find(resource);
    if (cached != cache.end()) return cached.value();
    QFile file(resource);
    const QString text = file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
                                                       : QString();
    return *cache.insert(resource, text);
}

// 正文用等宽字体并保留换行：许可条款按固定列宽硬折行，比例字体下缩进会错位。
QString bodyHtml(const LicenseComponent &component)
{
    QString html = QStringLiteral("<p><b>%1</b> · %2</p>")
                       .arg(component.name.toHtmlEscaped(), component.license.toHtmlEscaped());
    if (!component.url.isEmpty()) {
        const QString escaped = component.url.toHtmlEscaped();
        html += QStringLiteral("<p><a href=\"%1\">%1</a></p>").arg(escaped);
    }
    for (const LicenseText &text : component.texts) {
        html += QStringLiteral("<h3>%1</h3><pre>%2</pre>")
                    .arg(text.title.toHtmlEscaped(), licenseText(text.resource).toHtmlEscaped());
    }
    return html;
}

} // namespace

QWidget *createLicensesWidget()
{
    auto *widget = new QWidget;
    widget->setObjectName(QStringLiteral("licensesWidget"));
    // 外层弹窗的内容区把剩余空间留给底部的 stretch，这里必须自己占住高度，
    // 否则清单和条文只会按 sizeHint 画一小块，下半截留白。
    widget->setMinimumHeight(360);
    auto *layout = new QHBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    const QList<LicenseComponent> &components = licenseComponents();
    auto *list = new QListWidget(widget);
    list->setObjectName(QStringLiteral("licenseList"));
    // 清单宽度固定，切换组件时右侧正文不会左右跳动。
    list->setFixedWidth(196);
    for (const LicenseComponent &component : components) {
        auto *item = new QListWidgetItem(component.name, list);
        // 版本只在有值时追加，避免出现「组件名 」这种尾随空格。
        item->setToolTip(component.version.isEmpty()
                             ? component.license
                             : QCoreApplication::translate("LicensesWidget", "%1 · Version %2")
                                   .arg(component.license, component.version));
    }
    layout->addWidget(list, 0);

    auto *browser = new QTextBrowser(widget);
    browser->setObjectName(QStringLiteral("licenseText"));
    browser->setOpenExternalLinks(true);
    browser->setFrameShape(QFrame::NoFrame);
    browser->document()->setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    // 许可文本按固定列宽硬折行，宽度不够时允许再折行，不出现横向滚动条。
    browser->document()->setDefaultStyleSheet(QStringLiteral("pre { white-space: pre-wrap; }"));
    layout->addWidget(browser, 1);

    // 清单行与组件列表同序，选中行直接当索引用，不需要再查名字。
    QObject::connect(list, &QListWidget::currentRowChanged, browser, [browser, components](int row) {
        if (row < 0 || row >= components.size()) {
            browser->clear();
            return;
        }
        browser->setHtml(bodyHtml(components.at(row)));
        // 换组件时回到顶部，否则会停在上一个许可的中间位置。
        browser->verticalScrollBar()->setValue(0);
    });
    list->setCurrentRow(0);
    return widget;
}
