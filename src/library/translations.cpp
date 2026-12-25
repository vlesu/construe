// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "library/library.h"

#include "base_util/files.h"

#include <algorithm>
#include <filesystem>
#include <set>

namespace construe::library {

namespace {

std::string unescape(std::string s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char n = s[i + 1];
            if (n == 'n' || n == 't' || n == '\\') {
                out += n == 'n' ? '\n' : n == 't' ? '\t' : '\\';
                ++i;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

}

std::vector<std::pair<std::string, std::string>> parseTranslations(const std::string& text) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string src = unescape(line.substr(0, tab));
        std::string rest = line.substr(tab + 1);
        if (const size_t t2 = rest.find('\t'); t2 != std::string::npos) rest = rest.substr(0, t2);
        std::string dst = unescape(rest);
        if (src.empty() || dst.empty()) continue;
        out.emplace_back(std::move(src), std::move(dst));
    }
    return out;
}

Translations loadTranslations(const std::vector<std::string>& folders, const std::string& language,
                              const std::vector<std::string>& packageDirs) {
    Translations tr;
    tr.language = language;
    if (language == "ru" || language.empty()) return tr;
    std::vector<std::string> all = folders;
    all.insert(all.end(), packageDirs.begin(), packageDirs.end());
    for (const auto& f : all) {
        const auto bytes = readFileBytes(u8path(f) / "i18n" / u8path(language + ".tsv"));
        if (!bytes) continue;
        std::string text = *bytes;
        if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
        for (auto& [src, dst] : parseTranslations(text)) tr.texts.try_emplace(std::move(src), std::move(dst));
    }
    return tr;
}

const std::vector<DefaultSection>& defaultSections() {
    static const std::vector<DefaultSection> table{{LIB_SECTION_USER_PARTS, {"Мои детали", "My parts"}},
                                                   {LIB_SECTION_USER_SOLUTIONS, {"Мои решения", "My solutions"}}};
    return table;
}

std::string defaultSectionKey(const std::string& text) {
    for (const auto& d : defaultSections())
        for (const char* n : d.names)
            if (text == n) return d.key;
    return {};
}

std::vector<std::string> defaultSectionNames(const std::string& key) {
    for (const auto& d : defaultSections())
        if (key == d.key) return {d.names.begin(), d.names.end()};
    return {};
}

std::vector<std::string> migrateSection(std::vector<std::string> section) {
    if (!section.empty())
        if (std::string key = defaultSectionKey(section.front()); !key.empty()) section.front() = std::move(key);
    return section;
}

const std::string& translate(const Translations& tr, const std::string& text) {
    const auto it = tr.texts.find(text);
    return it != tr.texts.end() ? it->second : text;
}

std::string standardText(const std::string& code, const std::string& language) {
    if (language == "ru" || language.empty()) return code;
    static const std::pair<const char*, const char*> words[] = {
        {"ГОСТ", "GOST"}, {"Р", "R"}, {"ИСО", "ISO"}, {"ОСТ", "OST"}, {"ТУ", "TU"}, {"СТ", "ST"}, {"СЭВ", "SEV"}};
    std::string out, word;
    auto flush = [&] {
        for (const auto& [ru, en] : words)
            if (word == ru) {
                word = en;
                break;
            }
        out += word;
        word.clear();
    };
    for (const char c : code) {
        if (c == ' ' || c == '/') {
            flush();
            out += c;
        } else {
            word += c;
        }
    }
    flush();
    return out;
}

std::vector<std::string> packageDirs(const Catalog& catalog) {
    std::vector<std::string> out;
    for (const auto& it : catalog.items)
        if (it.shadowedBy.empty()) out.push_back(it.package.dir);
    return out;
}

std::vector<std::string> libraryLanguages(const std::vector<std::string>& folders, const std::vector<std::string>& packageDirs) {
    std::set<std::string> out;
    std::vector<std::string> all = folders;
    all.insert(all.end(), packageDirs.begin(), packageDirs.end());
    for (const auto& f : all) {
        std::error_code ec;
        const std::filesystem::path dir = u8path(f) / "i18n";
        if (!std::filesystem::is_directory(dir, ec)) continue;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            const std::string name = u8str(e.path().filename());
            if (name.size() > 4 && name.compare(name.size() - 4, 4, ".tsv") == 0 && name != "ru.tsv") out.insert(name.substr(0, name.size() - 4));
        }
    }
    return {out.begin(), out.end()};
}

}
