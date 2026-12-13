#pragma once

#include "TagDeck.h"
#include "TagText.h"

#include <SKSE/SKSE.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace VxTLegacyIni
{
    inline std::string Lower(std::string_view text)
    {
        std::string result(text);
        std::transform(result.begin(), result.end(), result.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return result;
    }

    inline std::optional<bool> ParseBool(std::string_view value)
    {
        const auto word = Lower(value);
        if (word.empty() || word == "true" || word == "yes" || word == "on" || word == "1") return true;
        if (word == "false" || word == "no" || word == "off" || word == "0") return false;
        return std::nullopt;
    }

    inline std::optional<VxTTagDeck::Forms> ParseForms(std::string_view value)
    {
        VxTTagDeck::Forms forms;
        while (!value.empty()) {
            const auto comma = value.find(',');
            auto token = VariousTagText::Trim(value.substr(0, comma));
            if (token.starts_with("0x") || token.starts_with("0X")) token.remove_prefix(2);
            if (token.empty()) return std::nullopt;
            std::uint32_t form{};
            const auto* end = token.data() + token.size();
            const auto [ptr, error] = std::from_chars(token.data(), end, form, 16);
            if (error != std::errc{} || ptr != end) return std::nullopt;
            forms.insert(form);
            if (comma == std::string_view::npos) break;
            value.remove_prefix(comma + 1);
        }
        return forms;
    }

    inline void Read(std::string_view source, std::string_view filename,
        VxTTagDeck::Product product, VxTTagDeck::LegacyRules& rules)
    {
        using VariousTagText::Trim;
        const bool books = product == VxTTagDeck::Product::kBook;
        if (source.starts_with("\xEF\xBB\xBF")) source.remove_prefix(3);
        std::string plugin;
        std::size_t lineNumber = 0;
        while (!source.empty()) {
            ++lineNumber;
            const auto newline = source.find('\n');
            const auto line = Trim(source.substr(0, newline));
            source.remove_prefix(newline == std::string_view::npos ? source.size() : newline + 1);
            if (line.empty() || line.starts_with(';') || line.starts_with('#')) continue;

            if (line.starts_with('[') && line.ends_with(']')) {
                plugin.clear();
                constexpr std::string_view prefix = "plugin:";
                const auto section = Trim(line.substr(1, line.size() - 2));
                if (Lower(section.substr(0, prefix.size())) == prefix) {
                    plugin = Lower(Trim(section.substr(prefix.size())));
                    if (plugin == "examplemodthatihopeisntreal1.esp" ||
                        plugin == "examplemodthatihopeisntreal2.esp" ||
                        plugin == "examplemodthatihopeisntreal3.esp") {
                        plugin.clear();
                    }
                }
                continue;
            }
            if (plugin.empty()) continue;
            const auto separator = line.find('=');
            if (separator == std::string_view::npos) continue;
            auto key = Lower(Trim(line.substr(0, separator)));
            if (books) {
                std::erase_if(key, [](unsigned char ch) {
                    return std::isspace(ch) || ch == '-' || ch == '_';
                });
            }
            const auto value = Trim(line.substr(separator + 1));
            if (key == "tag") {
                VxTTagDeck::Tags tags;
                for (const auto label : VariousTagText::TagLabels(value)) tags.emplace_back(label);
                rules[plugin].tag = std::move(tags);
            } else if (key == "includeforms" || key == "excludeforms") {
                if (auto forms = ParseForms(value)) {
                    auto& rule = rules[plugin];
                    (key == "includeforms" ? rule.includeForms : rule.excludeForms) = std::move(forms);
                } else {
                    SKSE::log::warn("{}:{}: ignored invalid {}", filename, lineNumber, key);
                }
            } else if (key == "modnametags" || (books && key == "skilltags")) {
                if (const auto enabled = ParseBool(value)) {
                    auto& rule = rules[plugin];
                    (key == "modnametags" ? rule.tagEnabled : rule.skillTagsEnabled) = *enabled;
                } else {
                    SKSE::log::warn("{}:{}: ignored invalid {}", filename, lineNumber, key);
                }
            }
        }
    }
}
