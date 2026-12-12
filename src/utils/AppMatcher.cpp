#include "AppMatcher.h"

#include <algorithm>

namespace AppMatcher {

namespace {

// 字符共享低 6 位时可能误命中，只用来排除一定不匹配的条目。
quint64 characterMask(QStringView text)
{
    quint64 mask = 0;
    for (QChar c : text) mask |= quint64(1) << (c.unicode() & 63);
    return mask;
}

} // namespace

Entry buildEntry(const QString &name, const QString &path, const QString &desc)
{
    Entry entry;
    entry.lowerName = name.toLower();
    entry.lowerDesc = desc.toLower();
    entry.lowerPath = path.toLower();
    if (std::any_of(name.begin(), name.end(), [](QChar c) {
        return c.unicode() >= 0x3400 && c.unicode() <= 0x9FFF;
    })) {
        entry.pinyin = PinyinConverter::convert(name);
    }
    // 首字母的每个字符都出现在全拼里。
    entry.characters = characterMask(entry.lowerName) | characterMask(entry.lowerDesc)
                       | characterMask(entry.pinyin.full);
    return entry;
}

Query::Query(const QString &text)
    : query(text.trimmed().toLower())
    , characters(characterMask(query))
    , singleToken(std::all_of(query.cbegin(), query.cend(), [](QChar c) { return c.isLetterOrNumber(); }))
{
}

Match Query::evaluate(const Entry &entry) const
{
    if (query.isEmpty()) return {true, 0};
    if (characters & ~entry.characters) return {};

    const QString &name = entry.lowerName;
    const auto pos = name.indexOf(query);
    if (pos == 0) return {true, name.size() == query.size() ? ExactName : NamePrefix};

    // 直接检查命中位置的词边界，避免为每个应用拆分并保存一份词表。
    if (pos > 0 && singleToken) {
        for (auto i = pos; i >= 0; i = name.indexOf(query, i + 1))
            if (!name.at(i - 1).isLetterOrNumber()) return {true, TokenPrefix};
    }

    if (query.size() >= 2 && !entry.pinyin.full.isEmpty()) {
        const auto full = entry.pinyin.full.indexOf(query);
        if (full == 0) return {true, PinyinPrefix};
        const auto initials = entry.pinyin.initials.indexOf(query);
        if (initials == 0) return {true, AcronymPrefix};
        if (full > 0) return {true, PinyinContains};
        if (initials > 0) return {true, AcronymContains};
    }

    if (pos > 0) return {true, NameContains};
    const auto desc = entry.lowerDesc.indexOf(query);
    if (desc < 0) return {};
    return {true, desc == 0 ? DescPrefix : DescContains};
}

bool ranksBefore(const Entry &a, const RankKey &ka, const Entry &b, const RankKey &kb)
{
    // 字典序比较：档位优先，频次只在同档内生效，永远不能跨档。
    if (ka.score != kb.score) return ka.score > kb.score;
    if (ka.count != kb.count) return ka.count > kb.count;
    if (ka.lastUsed != kb.lastUsed) return ka.lastUsed > kb.lastUsed;
    // 频次相同时沿用确定性决胜：短名优先，再按名称与路径字典序。
    if (a.lowerName.size() != b.lowerName.size()) return a.lowerName.size() < b.lowerName.size();
    if (a.lowerName != b.lowerName) return a.lowerName < b.lowerName;
    return a.lowerPath < b.lowerPath;
}

bool usageRanksBefore(const RankKey &ka, const RankKey &kb)
{
    if (ka.count != kb.count) return ka.count > kb.count;
    return ka.lastUsed > kb.lastUsed;
}

bool ranksBefore(const Entry &a, int scoreA, const Entry &b, int scoreB)
{
    return ranksBefore(a, RankKey{scoreA, 0, 0}, b, RankKey{scoreB, 0, 0});
}

} // namespace AppMatcher
