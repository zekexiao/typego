#include "ScreenshotSettingsWidget.h"

#include "PluginSettingsLayout.h"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <utility>

ScreenshotSettingsWidget::ScreenshotSettingsWidget(const Values &values, QWidget *parent,
                                                   std::function<void(const Values &)> changed,
                                                   std::function<int()> clearHistory)
    : QWidget(parent)
    , m_values(values)
    , m_changed(std::move(changed))
    , m_clearHistory(std::move(clearHistory))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    // 文件：保存目录单独一张卡片，路径输入框独占一行。
    layout->addWidget(PluginSettingsLayout::createSection(tr("Files"), this));
    QVBoxLayout *fileLayout = nullptr;
    auto *fileGroup = PluginSettingsLayout::createGroup(this, &fileLayout);
    layout->addWidget(fileGroup);

    auto *dirRow = new QWidget(fileGroup);
    dirRow->setObjectName(QStringLiteral("settingsRow"));
    dirRow->setMinimumHeight(40);
    auto *dirRowLayout = new QHBoxLayout(dirRow);
    dirRowLayout->setContentsMargins(0, 0, 0, 0);
    dirRowLayout->setSpacing(12);
    auto *dirLabel = new QLabel(tr("Save folder"), dirRow);
    dirLabel->setObjectName(QStringLiteral("settingLabel"));
    m_saveDir = new QLineEdit(values.saveDir, dirRow);
    m_saveDir->setPlaceholderText(tr("Pictures\\TypeGo Screenshots"));
    auto *browse = new QPushButton(tr("Browse..."), dirRow);
    browse->setAccessibleName(tr("Save folder"));
    dirRowLayout->addWidget(dirLabel, 1);
    dirRowLayout->addWidget(m_saveDir, 2);
    dirRowLayout->addWidget(browse, 0, Qt::AlignVCenter);
    fileLayout->addWidget(dirRow);

    // 历史：条数与清理放在同一张卡片。
    layout->addWidget(PluginSettingsLayout::createSection(tr("History"), this));
    QVBoxLayout *historyLayout = nullptr;
    auto *historyGroup = PluginSettingsLayout::createGroup(this, &historyLayout);
    layout->addWidget(historyGroup);

    m_historyLimit = new QSpinBox(historyGroup);
    m_historyLimit->setRange(0, 200);
    m_historyLimit->setValue(qBound(0, values.historyLimit, 200));
    m_historyLimit->setToolTip(tr("0 disables screenshot history"));
    // 数字输入框固定宽度：跟着标题一起拉伸会变成一条横贯弹窗的长条。
    m_historyLimit->setFixedWidth(96);
    m_historyLimit->setAlignment(Qt::AlignCenter);
    PluginSettingsLayout::addRow(historyGroup, tr("History size"), m_historyLimit);

    PluginSettingsLayout::addDivider(historyGroup);

    m_count = new QLabel(historyGroup);
    m_count->setObjectName(QStringLiteral("muted"));
    auto *clear = new QPushButton(tr("Clear history"), historyGroup);
    clear->setObjectName(QStringLiteral("danger"));
    PluginSettingsLayout::addRow(historyGroup, m_count, clear);

    // 取景：放大镜开关和倍数放在一起。
    layout->addWidget(PluginSettingsLayout::createSection(tr("Selection"), this));
    QVBoxLayout *magnifierLayout = nullptr;
    auto *magnifierGroup = PluginSettingsLayout::createGroup(this, &magnifierLayout);
    layout->addWidget(magnifierGroup);
    magnifierLayout->setSpacing(8);

    m_magnifier = new QCheckBox(tr("Show magnifier while selecting"), magnifierGroup);
    m_magnifier->setChecked(values.magnifier);
    magnifierLayout->addWidget(m_magnifier);

    m_magnifierZoom = new QSpinBox(magnifierGroup);
    m_magnifierZoom->setRange(2, 20);
    m_magnifierZoom->setValue(qBound(2, values.magnifierZoom, 20));
    m_magnifierZoom->setSuffix(tr("x"));
    m_magnifierZoom->setFixedWidth(96);
    m_magnifierZoom->setAlignment(Qt::AlignCenter);
    PluginSettingsLayout::addRow(magnifierGroup, tr("Magnifier zoom"), m_magnifierZoom);

    auto *hint = new QLabel(tr("Default shortcut: F1 (Ctrl+Z undo, Ctrl+S save, Enter copy, Ctrl+P pin)."), this);
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("muted"));
    layout->addWidget(hint);
    updateCount(values.historyCount);

    connect(browse, &QPushButton::clicked, this, &ScreenshotSettingsWidget::browse);
    connect(m_saveDir, &QLineEdit::editingFinished, this, [this]() {
        m_values.saveDir = m_saveDir->text().trimmed();
        notify();
    });
    connect(m_historyLimit, &QSpinBox::valueChanged, this, [this](int value) {
        m_values.historyLimit = value;
        notify();
    });
    connect(m_magnifier, &QCheckBox::toggled, this, [this](bool checked) {
        m_values.magnifier = checked;
        notify();
    });
    connect(m_magnifierZoom, &QSpinBox::valueChanged, this, [this](int value) {
        m_values.magnifierZoom = value;
        notify();
    });
    connect(clear, &QPushButton::clicked, this, [this]() {
        if (QMessageBox::question(this, tr("Clear screenshot history"),
                tr("Delete all saved screenshots? This cannot be undone."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        if (m_clearHistory) updateCount(m_clearHistory());
    });
}

void ScreenshotSettingsWidget::notify()
{
    if (m_changed) m_changed(m_values);
}

void ScreenshotSettingsWidget::updateCount(int count)
{
    m_values.historyCount = count;
    m_count->setText(tr("%n screenshot(s) in history", nullptr, count));
}

void ScreenshotSettingsWidget::browse()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose save folder"), m_saveDir->text());
    if (dir.isEmpty()) return;
    m_saveDir->setText(QDir::toNativeSeparators(dir));
    m_values.saveDir = dir;
    notify();
}
