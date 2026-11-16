/*
 * SkyrimNet Physical Diaries - a Skyrim SKSE plugin that turns SkyrimNet NPC
 * diary entries into books you can find and read in the world.
 * Copyright (C) 2026 Zevick
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "NeverWrite.h"
#include "Config.h"

#include <algorithm>
#include <format>
#include <optional>

namespace SkyrimNetDiaries::NeverWrite {

    namespace {
        // A bare editor ID (no plugin), or `Plugin|0xFormID|Name`.  One that doesn't resolve is kept, unresolved.
        struct Entry {
            std::string plugin;     // empty: `name` is an editor ID
            RE::FormID local = 0;
            std::string name;       // what the MCM shows; may be empty in a hand-written entry
            RE::FormID formId = 0;  // 0: not resolved
        };

        // Game thread (read at kDataLoaded, then only by the MCM and the day's picks).
        std::vector<Entry> g_npcs;
        std::vector<Entry> g_factions;

        std::string Trim(std::string_view s) {
            const auto first = s.find_first_not_of(" \t");
            if (first == std::string_view::npos) return {};
            return std::string(s.substr(first, s.find_last_not_of(" \t") - first + 1));
        }

        // The separators can't be in a stored name (nor ';', which the INI reader takes as a comment).
        std::string Sanitize(std::string_view name) {
            std::string out(name);
            std::erase_if(out, [](char c) { return c == ',' || c == '|' || c == ';'; });
            return Trim(out);
        }

        std::string Label(const Entry& e) {
            return !e.name.empty() ? e.name : std::format("{}|0x{:06X}", e.plugin, e.local);
        }

        // The load-order FormID; a light plugin's local ID is 12 bits.
        RE::FormID Resolve(const std::string& plugin, RE::FormID& local) {
            auto* handler = RE::TESDataHandler::GetSingleton();
            const auto* file = handler ? handler->LookupModByName(plugin) : nullptr;
            if (!file || file->compileIndex == 0xFF) return 0;
            local &= file->compileIndex == 0xFE ? 0xFFF : 0xFFFFFF;
            return handler->LookupFormID(local, plugin);
        }

        // A form from a plugin; none for one created during play.
        std::optional<Entry> ToEntry(const RE::TESForm* form, std::string_view name) {
            const auto* file = form ? form->GetFile(0) : nullptr;
            if (!file || (form->GetFormID() >> 24) == 0xFF) return std::nullopt;
            return Entry{ std::string(file->GetFilename()), form->GetLocalFormID(), Sanitize(name), form->GetFormID() };
        }

        // Factions: editor IDs or `Plugin|0xFormID`, checked to be factions.  NPCs: `Plugin|0xFormID|Name` only.
        std::vector<Entry> Parse(const Config::ListSetting& setting, bool factions) {
            std::vector<Entry> entries;
            const std::string text = Config::GetSingleton()->Get(setting);
            std::size_t start = 0;
            while (start < text.size()) {
                auto end = text.find(',', start);
                if (end == std::string::npos) end = text.size();
                const std::string_view item = std::string_view(text).substr(start, end - start);
                start = end + 1;
                if (Trim(item).empty()) continue;
                const auto bar = item.find('|');
                if (bar == std::string_view::npos && !factions) {
                    SKSE::log::warn("[NeverWrite] {}: '{}' isn't Plugin|0xFormID|Name, skipped", setting.key, Trim(item));
                    continue;
                }
                if (bar == std::string_view::npos) {
                    // Editor IDs are kept at runtime by powerofthree's Tweaks (Load EditorIDs), which SkyrimNet requires.
                    Entry e{ .name = Trim(item) };
                    const auto* faction = RE::TESForm::LookupByEditorID<RE::TESFaction>(e.name);
                    e.formId = faction ? faction->GetFormID() : 0;
                    if (e.formId == 0) SKSE::log::info("[NeverWrite] {}: no faction has the editor ID {}, kept", setting.key, e.name);
                    entries.push_back(std::move(e));
                    continue;
                }
                const auto rest = item.substr(bar + 1);
                const auto bar2 = rest.find('|');
                Entry e{ .plugin = Trim(item.substr(0, bar)) };
                if (bar2 != std::string_view::npos) e.name = Trim(rest.substr(bar2 + 1));
                try {
                    e.local = static_cast<RE::FormID>(std::stoul(Trim(rest.substr(0, bar2)), nullptr, 16));
                } catch (...) {
                    SKSE::log::warn("[NeverWrite] {}: '{}' isn't Plugin|0xFormID, skipped", setting.key, Trim(item));
                    continue;
                }
                e.formId = Resolve(e.plugin, e.local);
                if (e.formId == 0) {
                    SKSE::log::info("[NeverWrite] {}: {} isn't loaded, kept", setting.key, Trim(item));
                } else if (factions && !RE::TESForm::LookupByID<RE::TESFaction>(e.formId)) {
                    SKSE::log::info("[NeverWrite] {}: {} isn't a faction, kept", setting.key, Trim(item));
                    e.formId = 0;
                }
                entries.push_back(std::move(e));
            }
            return entries;
        }

        void Store(const Config::ListSetting& setting, const std::vector<Entry>& entries) {
            std::string text;
            for (const auto& e : entries) {
                if (!text.empty()) text += ", ";
                if (e.plugin.empty()) {
                    text += e.name;
                    continue;
                }
                text += std::format("{}|0x{:06X}", e.plugin, e.local);
                if (!e.name.empty()) text += "|" + e.name;
            }
            auto* config = Config::GetSingleton();
            config->Set(setting, std::move(text));
            config->Save();
        }

        bool Holds(const std::vector<Entry>& entries, RE::FormID formId) {
            return std::ranges::any_of(entries, [formId](const Entry& e) { return e.formId == formId; });
        }

        std::vector<std::string> Labels(const std::vector<Entry>& entries) {
            std::vector<std::string> labels;
            for (const auto& e : entries) labels.push_back(Label(e));
            return labels;
        }

        void RemoveAt(std::vector<Entry>& entries, int index, const Config::ListSetting& setting) {
            if (index < 0 || index >= static_cast<int>(entries.size())) return;
            SKSE::log::info("[NeverWrite] {}: {} removed", setting.key, Label(entries[index]));
            entries.erase(entries.begin() + index);
            Store(setting, entries);
        }
    }

    void OnDataLoaded() {
        g_npcs = Parse(Config::kNpcNeverWrite, false);
        g_factions = Parse(Config::kNpcExcludeFactions, true);
        SKSE::log::info("[NeverWrite] {} NPC(s) and {} faction(s) never write; only unique NPCs: {}", g_npcs.size(),
                        g_factions.size(), Config::GetSingleton()->Get(Config::kNpcUniqueOnly) != 0);
    }

    std::string ExcludedBy(RE::Actor* a_actor) {
        if (IsListed(a_actor)) return "Never Write list";
        if (Config::GetSingleton()->Get(Config::kNpcUniqueOnly) != 0) {
            const auto* base = a_actor->GetActorBase();
            if (!base || !base->IsUnique()) return "not unique";
        }
        for (const auto& e : g_factions) {
            const auto* faction = e.formId ? RE::TESForm::LookupByID<RE::TESFaction>(e.formId) : nullptr;
            if (faction && a_actor->IsInFaction(faction)) return "faction " + Label(e);
        }
        return {};
    }

    bool IsListed(const RE::Actor* a_actor) { return a_actor && Holds(g_npcs, a_actor->GetFormID()); }

    int AddNpc(RE::Actor* a_actor) {
        if (!a_actor || a_actor->IsPlayerRef()) return -1;
        if (IsListed(a_actor)) return 0;
        auto e = ToEntry(a_actor, a_actor->GetDisplayFullName());
        if (!e) return -1;
        SKSE::log::info("[NeverWrite] {} ({}|0x{:06X}) never writes", e->name, e->plugin, e->local);
        g_npcs.push_back(std::move(*e));
        Store(Config::kNpcNeverWrite, g_npcs);
        return 1;
    }

    std::vector<std::string> NpcNames() { return Labels(g_npcs); }

    void RemoveNpc(int a_index) { RemoveAt(g_npcs, a_index, Config::kNpcNeverWrite); }

    // The lookup ignores case; stored as the bare editor ID, in the faction's own spelling.
    int AddFaction(std::string_view a_editorId) {
        const auto typed = Trim(a_editorId);
        auto* faction = typed.empty() ? nullptr : RE::TESForm::LookupByEditorID<RE::TESFaction>(typed);
        if (!faction) {
            SKSE::log::info("[NeverWrite] No faction has the editor ID '{}'", typed);
            return -1;
        }
        if (Holds(g_factions, faction->GetFormID())) return 0;
        const char* editorId = faction->GetFormEditorID();
        Entry e{ .name = editorId && *editorId ? editorId : typed, .formId = faction->GetFormID() };
        SKSE::log::info("[NeverWrite] Faction {} (0x{:08X}) never writes", e.name, e.formId);
        g_factions.push_back(std::move(e));
        Store(Config::kNpcExcludeFactions, g_factions);
        return 1;
    }

    std::vector<std::string> FactionNames() { return Labels(g_factions); }

    void RemoveFaction(int a_index) { RemoveAt(g_factions, a_index, Config::kNpcExcludeFactions); }

}  // namespace SkyrimNetDiaries::NeverWrite
