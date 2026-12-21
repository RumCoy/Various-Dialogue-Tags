#include "Menu.h"

#include "Config.h"

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <SKSEMenuFramework.h>

#include <array>
#include <cstddef>

namespace VariousDialogueTags::Menu
{
    namespace
    {
        constexpr std::array<VariousTagText::Style, 3> kWrapperStyles{
            VariousTagText::Style::kBrackets,
            VariousTagText::Style::kParentheses,
            VariousTagText::Style::kBraces
        };
        constexpr std::array<VariousTagText::Position, 2> kTagPositions{
            VariousTagText::Position::kStart,
            VariousTagText::Position::kEnd
        };

        [[nodiscard]] int WrapperStyleIndex(VariousTagText::Style style) noexcept
        {
            for (std::size_t index = 0; index < kWrapperStyles.size(); ++index) {
                if (kWrapperStyles[index] == style) return static_cast<int>(index);
            }
            return 0;
        }

        [[nodiscard]] int TagPositionIndex(VariousTagText::Position position) noexcept
        {
            return position == VariousTagText::Position::kStart ? 0 : 1;
        }

        [[nodiscard]] bool IsAvailable()
        {
            return SKSEMenuFramework::IsInstalled() &&
                   SKSEMenuFramework::GetMenuFrameworkVersion() > 0.0F;
        }

        void __stdcall RenderSettings()
        {
            auto& config = Config::GetSingleton();
            bool enabled = config.Enabled();
            if (ImGuiMCP::Checkbox("Enable Various Dialogue Tags", &enabled)) {
                (void)config.SetEnabledFromMenu(enabled);
            }

            bool immersiveMode = config.ImmersiveMode();
            if (ImGuiMCP::Checkbox("Enable \"immersive\" mode (hide tags when they all match)", &immersiveMode)) {
                (void)config.SetImmersiveModeFromMenu(immersiveMode);
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: OFF\n"
                    "> Hides tags if all tags in the dialogue menu match\n"
                    "> Tags will only appear when different tags/mods are present in the same menu");
            }

            bool pluginNameFallbackEnabled = config.PluginNameFallbackEnabled();
            if (ImGuiMCP::Checkbox(
                    "Allow plugin-filename fallback tags", &pluginNameFallbackEnabled)) {
                (void)config.SetPluginNameFallbackEnabledFromMenu(pluginNameFallbackEnabled);
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: OFF\n"
                    "> Uses plugin filename as tag for unconfigured plugins");
            }

            bool officialContentTagsEnabled = config.OfficialContentTagsEnabled();
            if (ImGuiMCP::Checkbox(
                    "Allow tags for Official (vanilla/CC) content",
                    &officialContentTagsEnabled)) {
                (void)config.SetOfficialContentTagsEnabledFromMenu(officialContentTagsEnabled);
            }
            if (ImGuiMCP::IsItemHovered(0)) {
                ImGuiMCP::SetTooltip(
                    "DEFAULT: OFF\n"
                    "> Allows tags such as (Fishing) or (Skyrim)");
            }

            const bool dbvo1Compatibility = config.DBVO1CompatibilityEnabled();
            const auto hoverFlags = dbvo1Compatibility ? ImGuiMCP::ImGuiHoveredFlags_AllowWhenDisabled :
                ImGuiMCP::ImGuiHoveredFlags_None;
            constexpr auto dbvo1Tooltip =
                "Option locked to prevent dialogue issues with DBVO 1.\n"
                "Your saved preferences will be restored when DBVO 1 is removed or replaced with DBVO 2.";
            if (dbvo1Compatibility) ImGuiMCP::BeginDisabled();

            int wrapperStyle = WrapperStyleIndex(config.TagWrapperStyle());
            const char* wrapperStyleNames[] = {
                "Brackets [ ]",
                "Parentheses ( )",
                "Braces { }"
            };
            if (ImGuiMCP::Combo(
                    "Tag wrapper", &wrapperStyle, wrapperStyleNames,
                    static_cast<int>(kWrapperStyles.size()))) {
                (void)config.SetTagWrapperStyleFromMenu(
                    kWrapperStyles[static_cast<std::size_t>(wrapperStyle)]);
            }
            if (ImGuiMCP::IsItemHovered(hoverFlags)) {
                ImGuiMCP::SetTooltip(dbvo1Compatibility ? dbvo1Tooltip : "DEFAULT: BRACKETS");
            }

            int tagPosition = TagPositionIndex(config.TagPosition());
            const char* tagPositionNames[] = { "Start", "End" };
            if (ImGuiMCP::Combo(
                    "Tag position", &tagPosition, tagPositionNames,
                    static_cast<int>(kTagPositions.size()))) {
                (void)config.SetTagPositionFromMenu(
                    kTagPositions[static_cast<std::size_t>(tagPosition)]);
            }
            if (ImGuiMCP::IsItemHovered(hoverFlags)) {
                ImGuiMCP::SetTooltip(dbvo1Compatibility ? dbvo1Tooltip :
                    "DEFAULT: START\n"
                    "> Positions/places tags before or after text");
            }
            if (dbvo1Compatibility) {
                ImGuiMCP::EndDisabled();
                ImGuiMCP::TextUnformatted("Some options locked for DBVO 1 compatibility.");
            }
        }
    }

    void Register()
    {
        static bool registered = false;
        if (registered) return;

        if (!IsAvailable()) {
            SKSE::log::info("SKSE Menu Framework not detected; in-game settings menu unavailable");
            return;
        }

        SKSE::log::info(
            "SKSE Menu Framework: {}",
            SKSEMenuFramework::GetMenuFrameworkVersion());
        SKSEMenuFramework::SetSection("Various x Tags");
        SKSEMenuFramework::AddSectionItem("Dialogue", RenderSettings);
        registered = true;
    }
}
