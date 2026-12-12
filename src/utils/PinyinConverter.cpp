#include "PinyinConverter.h"

#include <iterator>

namespace {

struct Group {
    QStringView syllable;
    const char16_t *characters;
};

constexpr Group groups[] = {
    {u"", u""}, // 未收录的字符对应下标 0
#include "PinyinDict.inc"
};

// 编译期把同音字组展开为只读索引，启动时不再构造哈希表。
constexpr char16_t firstHan = 0x4E00;
struct Index {
    quint16 group[0xA000 - firstHan]{};

    constexpr Index()
    {
        for (quint16 i = 1; i < std::size(groups); ++i)
            for (auto p = groups[i].characters; *p; ++p)
                group[*p - firstHan] = i;
    }
};
constexpr Index indexByHan;

} // namespace

PinyinConverter::Keys PinyinConverter::convert(QStringView text)
{
    Keys keys;
    keys.full.reserve(text.size() * 4);
    keys.initials.reserve(text.size());
    for (QChar c : text) {
        if (c.isSurrogate()) continue;
        const unsigned offset = c.unicode() - firstHan;
        const auto id = offset < std::size(indexByHan.group) ? indexByHan.group[offset] : 0;
        if (id) {
            const QStringView syllable = groups[id].syllable;
            keys.full.append(syllable);
            keys.initials.append(syllable.front());
        } else {
            const QChar lower = c.toLower();
            keys.full.append(lower);
            if (c.isLetter()) keys.initials.append(lower);
        }
    }
    return keys;
}
