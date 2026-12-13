#pragma once

#include <string_view>

namespace VariousDialogueTags::EmbeddedData
{
    [[nodiscard]] std::string_view GetTagDeck() noexcept;
    [[nodiscard]] std::string_view GetOfficialTagDeck() noexcept;
}
