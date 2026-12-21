#include "Config.h"
#include "DBVO2LegacyCompatibility.h"
#include "DialogueMenuHook.h"
#include "EmbeddedData.h"
#include "Menu.h"
#include "VxTTagDeckVersion.h"
#include "VxTResource.h"

#include <filesystem>
#include <string>
#include <RE/T/TESDataHandler.h>
#include <SKSE/SKSE.h>
#include <spdlog/spdlog.h>
#include <Windows.h>

namespace
{
    void LogRuntimeEnvironment(const SKSE::LoadInterface* skse)
    {
        const auto runtimeVersion = skse->RuntimeVersion();
        const auto skseVersion = REL::Version::unpack(skse->SKSEVersion());
        SKSE::log::info(
            "Skyrim runtime: {}.{}.{}",
            runtimeVersion.major(), runtimeVersion.minor(), runtimeVersion.patch());
        SKSE::log::info(
            "SKSE: {}.{}.{}",
            skseVersion.major(), skseVersion.minor(), skseVersion.patch());
    }

    void OnSKSEMessage(SKSE::MessagingInterface::Message* message)
    {
        if (!message) {
            return;
        }

        static bool nativeVoiceOverLoaded = false;
        if (message->type == SKSE::MessagingInterface::kPostPostLoad) {
            nativeVoiceOverLoaded =
                ::GetModuleHandleW(L"DBVO.dll") != nullptr ||
                ::GetModuleHandleW(L"DBReV.dll") != nullptr;

            if (nativeVoiceOverLoaded) {
                VariousDialogueTags::DBVO2LegacyCompatibility::Install();
                SKSE::log::info("DBVO/DBReV detected; compatibility enabled");
            }
            return;
        }

        if (message->type != SKSE::MessagingInterface::kDataLoaded) {
            return;
        }

        const auto tagDeck = VariousDialogueTags::EmbeddedData::GetTagDeck();
        const auto officialTagDeck = VariousDialogueTags::EmbeddedData::GetOfficialTagDeck();
        if (tagDeck.empty() || officialTagDeck.empty()) {
            SKSE::log::critical("VDT initialization stopped: embedded Tag Deck data missing");
            return;
        }

        const bool loaded = VxTResource::Load(
            VxTResource::Snapshot{
                .revision = VXT_TAG_DECK_DATA_REVISION,
                .tagDeck = std::string(tagDeck),
                .officialTagDeck = std::string(officialTagDeck)
            },
            [](const VxTResource::Snapshot& snapshot, bool isExternal) {
                return VariousDialogueTags::Config::GetSingleton().Load(
                    snapshot.tagDeck,
                    snapshot.officialTagDeck,
                    "Data/SKSE/Plugins/VariousDialogueTags_UserConfig.toml",
                    "Data/SKSE/Plugins/VariousDialogueTags_tempCache.toml",
                    isExternal);
            });
        if (!loaded) return;

        if (auto* dataHandler = RE::TESDataHandler::GetSingleton();
            dataHandler && dataHandler->LookupLoadedModByName("DBVO.esp")) {
            if (nativeVoiceOverLoaded) {
                SKSE::log::info("DBVO.esp detected with a native voice-over plugin; using native compatibility");
            } else {
                VariousDialogueTags::Config::GetSingleton().EnableDBVO1Compatibility();
                SKSE::log::info("DBVO 1 detected; compatibility enabled");
            }
        }

        VariousDialogueTags::Menu::Register();
        SKSE::log::info("VDT initialized");
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    SKSE::Init(skse);
    spdlog::set_pattern("[%T.%e] [%=5t] [%l] %v");

#ifdef VXT_DEVELOPMENT_LOGGING
    if (auto logger = spdlog::default_logger()) {
        logger->set_level(spdlog::level::debug);
        logger->flush_on(spdlog::level::debug);
    }
#endif

    LogRuntimeEnvironment(skse);
    SKSE::log::info("VxT Tag Deck commit: {}", VXT_TAG_DECK_SHA);

    auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener(OnSKSEMessage)) {
        SKSE::log::critical("VDT initialization failed: SKSE messaging registration unavailable");
        return false;
    }

    VariousDialogueTags::DialogueMenuHook::Install();
    return true;
}
