#include <QtTest>

#include <QDir>
#include <QFile>
#include <QSet>
#include <QStringList>

#include "Licenses.h"

// 开源许可清单的完整性校验：
// 1. 「关于」页列出的每个组件都必须带上许可全文，且资源真实存在；
// 2. assets/licenses 里的每个文件都要在 licenses.qrc 登记，否则打包后读不到。
// 这里只读仓库和构建资源，不碰用户数据目录。
class TstLicenses : public QObject
{
    Q_OBJECT

private slots:
    void everyComponentHasLicenseText();
    void everyLicenseResourceIsBundled();

private:
    static QString licenseDir() { return QStringLiteral(TYPEGO_SOURCE_DIR "/assets/licenses"); }
};

void TstLicenses::everyComponentHasLicenseText()
{
    const QList<LicenseComponent> &components = licenseComponents();
    QVERIFY2(!components.isEmpty(), "许可清单为空");

    QSet<QString> names;
    for (const LicenseComponent &component : components) {
        QVERIFY2(!component.name.isEmpty(), "组件名不能为空");
        QVERIFY2(!names.contains(component.name), qPrintable(QStringLiteral("组件重复: ") + component.name));
        names.insert(component.name);
        QVERIFY2(!component.license.isEmpty(), qPrintable(QStringLiteral("组件缺少许可名称: ") + component.name));
        QVERIFY2(!component.texts.isEmpty(), qPrintable(QStringLiteral("组件缺少许可全文: ") + component.name));

        for (const LicenseText &text : component.texts) {
            QVERIFY2(text.resource.startsWith(QStringLiteral(":/licenses/")),
                     qPrintable(QStringLiteral("资源路径不在 :/licenses 下: ") + text.resource));
            const QString path = licenseDir() + QLatin1Char('/')
                + text.resource.section(QLatin1Char('/'), -1);
            QFile file(path);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(QStringLiteral("许可文件缺失: ") + path));
            // 空文件等于没有给出条款，必须当成失败而不是静默跳过。
            QVERIFY2(file.readAll().trimmed().size() > 200,
                     qPrintable(QStringLiteral("许可文件内容过短: ") + path));
        }
    }

    // Qt 是运行时的硬依赖，清单里没有它说明有人漏掉了许可页的核心条目。
    QVERIFY2(names.contains(QStringLiteral("Qt")), "许可清单缺少 Qt");
}

void TstLicenses::everyLicenseResourceIsBundled()
{
    QFile qrc(QStringLiteral(TYPEGO_SOURCE_DIR "/assets/licenses.qrc"));
    QVERIFY2(qrc.open(QIODevice::ReadOnly | QIODevice::Text), "assets/licenses.qrc 缺失");
    const QString content = QString::fromUtf8(qrc.readAll());

    const QDir dir(licenseDir());
    const QStringList files = dir.entryList({QStringLiteral("*.txt")}, QDir::Files);
    QVERIFY2(!files.isEmpty(), "assets/licenses 下没有许可文件");
    for (const QString &name : files) {
        QVERIFY2(content.contains(name), qPrintable(QStringLiteral("许可文件未登记到 licenses.qrc: ") + name));
    }
}

QTEST_GUILESS_MAIN(TstLicenses)

#include "tst_licenses.moc"
