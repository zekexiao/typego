#include "ClipboardSettingsWidget.h"

#include "PluginSettingsLayout.h"

#include <QCheckBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <utility>

ClipboardSettingsWidget::ClipboardSettingsWidget(const Values &values, QWidget *parent,
                                                 std::function<void(const Values &)> changed,
                                                 std::function<int()> clearHistory)
    : QWidget(parent), m_values(values), m_changed(std::move(changed)), m_clearHistory(std::move(clearHistory))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    // 历史：条数与清理放在同一张卡片里，相关设置不用在弹窗里来回找。
    layout->addWidget(PluginSettingsLayout::createSection(tr("History"), this));
    QVBoxLayout *historyLayout = nullptr;
    auto *historyGroup = PluginSettingsLayout::createGroup(this, &historyLayout);
    layout->addWidget(historyGroup);

    m_maxItems = new QSpinBox(historyGroup);
    m_maxItems->setRange(10, 200);
    m_maxItems->setValue(qBound(10, values.maxItems, 200));
    // 数字输入框固定宽度：跟着标题一起拉伸会变成一条横贯弹窗的长条。
    m_maxItems->setFixedWidth(96);
    m_maxItems->setAlignment(Qt::AlignCenter);
    PluginSettingsLayout::addRow(historyGroup, tr("History size"), m_maxItems);

    PluginSettingsLayout::addDivider(historyGroup);

    m_count = new QLabel(historyGroup);
    m_count->setObjectName(QStringLiteral("muted"));
    auto *clear = new QPushButton(tr("Clear history"), historyGroup);
    clear->setObjectName(QStringLiteral("danger"));
    PluginSettingsLayout::addRow(historyGroup, m_count, clear);

    // 记录内容：三个开关竖排，勾选状态一眼可见。
    layout->addWidget(PluginSettingsLayout::createSection(tr("Recorded content"), this));
    QVBoxLayout *captureLayout = nullptr;
    auto *captureGroup = PluginSettingsLayout::createGroup(this, &captureLayout);
    layout->addWidget(captureGroup);
    captureLayout->setSpacing(8);

    m_captureText = new QCheckBox(tr("Record copied text"), captureGroup);
    m_captureText->setChecked(values.captureText);
    captureLayout->addWidget(m_captureText);
    m_captureImages = new QCheckBox(tr("Record copied images"), captureGroup);
    m_captureImages->setChecked(values.captureImages);
    captureLayout->addWidget(m_captureImages);
    m_captureFiles = new QCheckBox(tr("Record copied files"), captureGroup);
    m_captureFiles->setChecked(values.captureFiles);
    captureLayout->addWidget(m_captureFiles);

    updateCount(values.count);

    connect(m_maxItems, &QSpinBox::valueChanged, this, [this](int value) {
        m_values.maxItems = value;
        notify();
    });
    connect(m_captureText, &QCheckBox::toggled, this, [this](bool checked) {
        m_values.captureText = checked;
        notify();
    });
    connect(m_captureImages, &QCheckBox::toggled, this, [this](bool checked) {
        m_values.captureImages = checked;
        notify();
    });
    connect(m_captureFiles, &QCheckBox::toggled, this, [this](bool checked) {
        m_values.captureFiles = checked;
        notify();
    });
    connect(clear, &QPushButton::clicked, this, [this]() {
        if (QMessageBox::question(this, tr("Clear clipboard history"),
                tr("Delete all recorded clipboard items? This cannot be undone."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        if (m_clearHistory) updateCount(m_clearHistory());
    });
}

void ClipboardSettingsWidget::notify()
{
    if (m_changed) m_changed(m_values);
}

void ClipboardSettingsWidget::updateCount(int count)
{
    m_values.count = count;
    m_count->setText(tr("%n item(s) recorded", nullptr, count));
}
