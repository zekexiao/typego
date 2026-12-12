#pragma once

#include <QString>

namespace PinyinConverter {

struct Keys {
    QString full;
    QString initials;
};

// 一次遍历生成全拼和首字母，跳过 UTF-16 代理项。
Keys convert(QStringView text);

} // namespace PinyinConverter
