#include "DialogueMenuHook.h"

#include "Config.h"
#include "FormOrigin.h"
#include "TagText.h"

#include <SKSE/SKSE.h>
#include <SKSE/Translation.h>

#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
    std::string MakeFallbackTag(std::string_view filename)
    {
        if (filename.empty()) {
            return {};
        }

        const auto extension = filename.find_last_of('.');
        const auto basename = filename.substr(0, extension);
        return basename.empty() ? std::string{} : std::string{ basename };
    }

    bool IsBlank(std::string_view text)
    {
        for (const auto character : text) {
            if (std::isspace(static_cast<unsigned char>(character)) == 0) {
                return false;
            }
        }
        return true;
    }

    void AddCandidate(
        std::array<const VariousDialogueTags::FormOrigin::Identity*, 4>& candidates,
        std::size_t& candidateCount,
        const VariousDialogueTags::FormOrigin::Identity& candidate)
    {
        if (!candidate.file || candidate.filename.empty()) {
            return;
        }

        for (std::size_t index = 0; index < candidateCount; ++index) {
            if (candidates[index]->file == candidate.file &&
                candidates[index]->localFormID == candidate.localFormID) {
                return;
            }
        }
        candidates[candidateCount++] = std::addressof(candidate);
    }

    void AddThirdPartyCandidates(
        std::array<const VariousDialogueTags::FormOrigin::Identity*, 4>& candidates,
        std::size_t& candidateCount,
        const VariousDialogueTags::FormOrigin::Provenance& provenance)
    {
        AddCandidate(candidates, candidateCount, provenance.winner);
        AddCandidate(candidates, candidateCount, provenance.origin);
    }

    struct TagResolution
    {
        std::string tag;
        std::string filename;
        std::uint32_t localFormID{};
    };

    TagResolution ResolveTag(
        const VariousDialogueTags::Config& config,
        const RE::TESTopic* topic,
        const RE::TESTopicInfo* topicInfo,
        bool pluginNameFallbackEnabled)
    {
        const auto topicProvenance = VariousDialogueTags::FormOrigin::Resolve(topic);
        const auto topicInfoProvenance = VariousDialogueTags::FormOrigin::Resolve(topicInfo);
        if (!topicProvenance && !topicInfoProvenance) {
            return {};
        }

        std::array<const VariousDialogueTags::FormOrigin::Identity*, 4> candidates{};
        std::size_t candidateCount = 0;

        if (topicInfoProvenance) {
            if (config.IsOfficialPlugin(topicInfoProvenance->origin.filename)) {
                AddCandidate(candidates, candidateCount, topicInfoProvenance->origin);
            } else {
                AddThirdPartyCandidates(candidates, candidateCount, *topicInfoProvenance);
                if (topicProvenance &&
                    !config.IsOfficialPlugin(topicProvenance->origin.filename)) {
                    AddThirdPartyCandidates(candidates, candidateCount, *topicProvenance);
                }
            }
        } else if (topicProvenance) {
            if (config.IsOfficialPlugin(topicProvenance->origin.filename)) {
                AddCandidate(candidates, candidateCount, topicProvenance->origin);
            } else {
                AddThirdPartyCandidates(candidates, candidateCount, *topicProvenance);
            }
        }

        for (std::size_t index = 0; index < candidateCount; ++index) {
            const auto* candidate = candidates[index];
            const auto* candidateRule = config.FindRule(candidate->filename);
            if (candidateRule &&
                candidateRule->Allows(candidate->localFormID, candidate->localFormIDIsLight) &&
                !candidateRule->tagEnabled) {
                return {};
            }
        }

        TagResolution configured;
        for (std::size_t index = 0; index < candidateCount; ++index) {
            const auto* candidate = candidates[index];
            if (config.IsOfficialPlugin(candidate->filename)) {
                continue;
            }
            const auto* candidateRule = config.FindRule(candidate->filename);
            if (!candidateRule || candidateRule->tag.empty() ||
                (candidateRule->requiresPluginNameFallback && (!pluginNameFallbackEnabled || !configured.tag.empty())) ||
                !candidateRule->Allows(candidate->localFormID, candidate->localFormIDIsLight)) {
                continue;
            }
            configured = TagResolution{
                .tag = candidateRule->tag,
                .filename = candidate->filename,
                .localFormID = candidate->localFormID
            };
            if (!candidateRule->requiresPluginNameFallback) break;
        }
        if (!configured.tag.empty()) return configured;

        if (pluginNameFallbackEnabled) {
            for (std::size_t index = 0; index < candidateCount; ++index) {
                const auto* candidate = candidates[index];
                if (config.IsOfficialPlugin(candidate->filename)) {
                    continue;
                }
                const auto* candidateRule = config.FindRule(candidate->filename);
                if (candidateRule &&
                    !candidateRule->Allows(candidate->localFormID, candidate->localFormIDIsLight)) {
                    continue;
                }
                auto tag = MakeFallbackTag(candidate->filename);
                if (!tag.empty()) {
                    return TagResolution{
                        .tag = std::move(tag),
                        .filename = candidate->filename,
                        .localFormID = candidate->localFormID
                    };
                }
            }
        }

        if (config.OfficialContentTagsEnabled()) {
            for (std::size_t index = 0; index < candidateCount; ++index) {
                const auto* candidate = candidates[index];
                if (!config.IsOfficialPlugin(candidate->filename)) {
                    continue;
                }
                const auto* candidateRule = config.FindRule(candidate->filename);
                if (!candidateRule || candidateRule->tag.empty() ||
                    (candidateRule->requiresPluginNameFallback && !pluginNameFallbackEnabled) ||
                    !candidateRule->Allows(candidate->localFormID, candidate->localFormIDIsLight)) {
                    continue;
                }
                return TagResolution{
                    .tag = candidateRule->tag,
                    .filename = candidate->filename,
                    .localFormID = candidate->localFormID
                };
            }
        }

        return {};
    }

    struct ConversationState
    {
        bool initialized{};
        RE::ObjectRefHandle speaker;
        const RE::MenuTopicManager::Dialogue* selectedDialogue{};
        RE::FormID selectedTopic{};
        RE::FormID selectedTopicInfo{};
        std::string originTag;
        bool pendingOrigin{};
        std::string pendingOriginTag;
        bool mainMenuKnown{};
        std::unordered_set<RE::FormID> mainMenuTopics;
        bool hasPreviousMenu{};
        std::string previousMenuSignature;
    };

    void SetObservedSelection(
        ConversationState& state,
        const RE::MenuTopicManager::Dialogue* selection)
    {
        state.selectedDialogue = selection;
        state.selectedTopic = selection && selection->parentTopic ?
            selection->parentTopic->GetFormID() : 0;
        state.selectedTopicInfo = selection && selection->parentTopicInfo ?
            selection->parentTopicInfo->GetFormID() : 0;
    }

    bool SelectionChanged(
        const ConversationState& state,
        const RE::MenuTopicManager::Dialogue* selection)
    {
        const auto topic = selection && selection->parentTopic ?
            selection->parentTopic->GetFormID() : 0;
        const auto topicInfo = selection && selection->parentTopicInfo ?
            selection->parentTopicInfo->GetFormID() : 0;
        return selection != state.selectedDialogue ||
               topic != state.selectedTopic ||
               topicInfo != state.selectedTopicInfo;
    }

    bool IsVisibleSelection(
        const RE::MenuTopicManager& topicManager,
        const RE::MenuTopicManager::Dialogue* selection)
    {
        if (!selection || !selection->parentTopic || !topicManager.dialogueList) {
            return false;
        }

        for (auto* option : *topicManager.dialogueList) {
            if (!option || !option->parentTopic) {
                continue;
            }
            if (option->parentTopic == selection->parentTopic &&
                !IsBlank(option->topicText.c_str())) {
                return true;
            }
        }
        return false;
    }

    bool IsTopLevelCandidate(const RE::MenuTopicManager& topicManager)
    {
        if (!topicManager.dialogueList) {
            return false;
        }

        for (auto* option : *topicManager.dialogueList) {
            if (!option || !option->parentTopic || !option->parentTopic->ownerBranch) {
                continue;
            }

            auto* branch = option->parentTopic->ownerBranch;
            if (branch->startingTopic != option->parentTopic) {
                continue;
            }

            for (auto* topLevelBranch : topicManager.topLevelBranches) {
                if (topLevelBranch == branch) {
                    return true;
                }
            }
        }

        return false;
    }

    struct PendingOption
    {
        RE::MenuTopicManager::Dialogue* option{};
        RE::FormID topicFormID{};
        std::string text;
        std::string cacheKey;
        TagResolution tag;
    };

    struct CachedOption
    {
        std::string source;
        std::string output;
        std::string tag;
        bool tagged{};
        VariousTagText::Style style{ VariousTagText::Style::kBrackets };
        VariousTagText::Position position{ VariousTagText::Position::kStart };
    };

    std::string MakeCacheKey(
        const RE::MenuTopicManager::Dialogue* option,
        RE::FormID topicFormID,
        RE::FormID topicInfoFormID)
    {
        return std::to_string(reinterpret_cast<std::uintptr_t>(option)) + '\n' +
               std::to_string(topicFormID) + '\n' + std::to_string(topicInfoFormID);
    }
}

namespace VariousDialogueTags
{
    void DialogueMenuHook::Install()
    {
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_DialogueMenu[0] };
        original_ = vtable.write_vfunc(0x4, &DialogueMenuHook::ProcessMessageHook);
        SKSE::log::debug("DialogueMenu hook installed");
    }

    RE::UI_MESSAGE_RESULTS DialogueMenuHook::ProcessMessageHook(RE::UIMessage& message)
    {
        static std::unordered_map<std::string, CachedOption> cache;
        static RE::FormID lastConversationRoot = 0;
        static ConversationState conversation;

        auto* topicManager = RE::MenuTopicManager::GetSingleton();
        const auto currentRoot = topicManager && topicManager->rootTopicInfo ?
            topicManager->rootTopicInfo->GetFormID() : 0;

        const bool menuClosing =
            message.type == RE::UI_MESSAGE_TYPE::kHide ||
            message.type == RE::UI_MESSAGE_TYPE::kForceHide;
        if (menuClosing) {
            cache.clear();
            lastConversationRoot = 0;
            conversation = {};
            return original_(this, message);
        }
        const bool rootChanged = currentRoot != lastConversationRoot;
        if (rootChanged) {
            cache.clear();
            lastConversationRoot = currentRoot;
        }

        const auto& config = Config::GetSingleton();
        const bool pluginNameFallbackEnabled = config.PluginNameFallbackEnabled();
        const bool dbvo1Compatibility = config.DBVO1CompatibilityEnabled();
        const auto tagWrapperStyle = config.TagWrapperStyle();
        const auto tagPosition = config.TagPosition();
        if (!config.Enabled() || !topicManager || !topicManager->dialogueList) {
            conversation = {};
            return original_(this, message);
        }

        if (!conversation.initialized || conversation.speaker != topicManager->speaker) {
            conversation = {};
            conversation.initialized = true;
            conversation.speaker = topicManager->speaker;
            SetObservedSelection(conversation, topicManager->lastSelectedDialogue);
        } else if (SelectionChanged(conversation, topicManager->lastSelectedDialogue)) {
            auto* selected = topicManager->lastSelectedDialogue;
            const bool visibleSelection = IsVisibleSelection(*topicManager, selected);
            SetObservedSelection(conversation, selected);
            conversation.pendingOrigin = visibleSelection;
            conversation.pendingOriginTag = visibleSelection ?
                ResolveTag(config, selected->parentTopic, selected->parentTopicInfo,
                    pluginNameFallbackEnabled).tag : std::string{};
        }

        const bool topLevelCandidate = IsTopLevelCandidate(*topicManager);

        std::vector<PendingOption> pending;
        std::unordered_set<std::string> visibleTags;
        std::string menuSignature;
        for (auto* option : *topicManager->dialogueList) {
            if (!option || !option->parentTopic) {
                continue;
            }

            std::string currentText = option->topicText.c_str();
            if (IsBlank(currentText)) {
                continue;
            }

            auto* topicInfo = option->parentTopicInfo;
            const auto topicFormID = option->parentTopic->GetFormID();
            const auto topicInfoFormID = topicInfo ? topicInfo->GetFormID() : 0;
            auto cacheKey = MakeCacheKey(option, topicFormID, topicInfoFormID);
            if (const auto cached = cache.find(cacheKey);
                cached != cache.end() && currentText == cached->second.output) {
                currentText = cached->second.source;
            }
            menuSignature.append(cacheKey);
            menuSignature.push_back('\0');
            auto tag = ResolveTag(
                config, option->parentTopic, topicInfo, pluginNameFallbackEnabled);
            if (!tag.tag.empty()) {
                visibleTags.insert(tag.tag);
            }
            pending.push_back(PendingOption{
                .option = option,
                .topicFormID = topicFormID,
                .text = currentText,
                .cacheKey = std::move(cacheKey),
                .tag = std::move(tag)
            });
        }

        bool mainMenu = false;
        if (topLevelCandidate) {
            if (!conversation.mainMenuKnown) {
                mainMenu = true;
            } else {
                for (const auto& option : pending) {
                    if (conversation.mainMenuTopics.contains(option.topicFormID)) {
                        mainMenu = true;
                        break;
                    }
                }
            }
        }
        if (mainMenu) {
            conversation.mainMenuKnown = true;
            for (const auto& option : pending) {
                conversation.mainMenuTopics.insert(option.topicFormID);
            }
        }

        const bool menuChanged = conversation.hasPreviousMenu &&
            menuSignature != conversation.previousMenuSignature;
        if (menuChanged) {
            if (mainMenu) {
                conversation.originTag.clear();
                conversation.pendingOrigin = false;
                conversation.pendingOriginTag.clear();
            } else if (conversation.pendingOrigin) {
                conversation.originTag = std::move(conversation.pendingOriginTag);
                conversation.pendingOrigin = false;
                conversation.pendingOriginTag.clear();
            }
        }

        const bool immersiveMode = config.ImmersiveMode() && visibleTags.size() <= 1;
        for (auto& item : pending) {
            const bool redundantTag = !conversation.originTag.empty() &&
                item.tag.tag == conversation.originTag;
            const bool shouldTag = !item.tag.tag.empty() &&
                !redundantTag && !immersiveMode;
            if (const auto cached = cache.find(item.cacheKey);
                cached != cache.end() && cached->second.source == item.text &&
                cached->second.tag == item.tag.tag && cached->second.tagged == shouldTag &&
                cached->second.style == tagWrapperStyle && cached->second.position == tagPosition) {
                item.option->topicText = cached->second.output;
                continue;
            }

            std::string output = item.text;
            if (shouldTag) {
                std::string displayText = item.text;
                if (item.text.starts_with('$') &&
                    !SKSE::Translation::Translate(item.text, displayText)) {
                    SKSE::log::debug("localization-unresolved: {}", item.text);
                    item.option->topicText = item.text;
                    continue;
                }
                if (IsBlank(displayText)) {
                    SKSE::log::debug("blank: {}", item.text);
                    item.option->topicText = item.text;
                    continue;
                }

                const auto missingTags = VariousTagText::RenderMissingTags(
                    displayText,
                    item.tag.tag,
                    tagWrapperStyle);
                if (!missingTags.empty()) {
                    // DBVO1 compatibility; DBVO1 splits on " (". Preserves any whitespace in the original text (for mod authors who added whitespaces at end of dialogue lines).
                    output = dbvo1Compatibility ? displayText + ' ' + missingTags :
                        VariousTagText::PlaceRenderedTags(displayText, missingTags, tagPosition);
                    SKSE::log::debug(
                        "tagged: plugin={} form={:X} text={}",
                        item.tag.filename, item.tag.localFormID, displayText);
                } else {
                    output = displayText;
                    SKSE::log::debug(
                        "redundant: plugin={} form={:X} text={}",
                        item.tag.filename, item.tag.localFormID, displayText);
                }
            }

            item.option->topicText = output;
            cache.insert_or_assign(std::move(item.cacheKey), CachedOption{
                .source = std::move(item.text),
                .output = std::move(output),
                .tag = std::move(item.tag.tag),
                .tagged = shouldTag,
                .style = tagWrapperStyle,
                .position = tagPosition
            });
        }

        conversation.hasPreviousMenu = !pending.empty();
        conversation.previousMenuSignature = std::move(menuSignature);

        return original_(this, message);
    }
}
