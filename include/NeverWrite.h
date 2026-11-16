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

#pragma once

#include "PCH.h"
#include <string>
#include <vector>

// Who NPC diaries never pick at random: the Never Write NPCs and factions (both in the INI, so every save), and
// with UniqueOnly every generic NPC.  Daily writers still write.  See docs/NPC_DIARIES.md#never-write.
namespace SkyrimNetDiaries::NeverWrite {

    // kDataLoaded: read both lists from the INI (the plugins are loaded, so their FormIDs resolve).
    void OnDataLoaded();

    // Game thread.  Why the actor isn't to be picked at random (for the log), or empty if they may be.
    std::string ExcludedBy(RE::Actor* a_actor);

    // The MCM (game thread).  Adds return 1 added, 0 already there, -1 can't (no actor, the player, or a form
    // created during play, which has no plugin to be found by in another save).
    bool IsListed(const RE::Actor* a_actor);
    int AddNpc(RE::Actor* a_actor);
    std::vector<std::string> NpcNames();
    void RemoveNpc(int a_index);

    // A faction by its editor ID, as the player typed it: -1 when no faction has it.
    int AddFaction(std::string_view a_editorId);
    std::vector<std::string> FactionNames();
    void RemoveFaction(int a_index);

}  // namespace SkyrimNetDiaries::NeverWrite
