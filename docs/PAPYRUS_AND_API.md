# Papyrus Scripts and APIs

SNPD's Papyrus surface (scripts and native functions), the theft API other mods can call, and the SKSE-message API other plugins can use to read diary text.

Code: `Source/Scripts/*.psc` → `Scripts/*.pex`, `src/PapyrusAPI.cpp`, `include/SkyrimNetPhysicalDiariesAPI.h`, the `SNPD_QUERY_*` handlers in `src/InterPluginAPI.cpp`.

---

## Scripts

| Script | Attached to | Role |
|---|---|---|
| `PhysicalDiaries_EventListener` | Quest in the ESP (`extends Quest`) | `OnInit`: registers for ModEvent `SkyrimNet_DiaryCreated` (the `snpd_diary_stolen` decorator is native, registered by the DLL; see [THEFT.md](THEFT.md)). `OnDiaryCreated`: passes the JSON payload to `PhysicalDiaries_Native.UpdateDiaryFromEvent`. Don't parse `actorFormId` in Papyrus: `as int` clamps FormIDs of `0x80000000` and up (ESL and high load-order NPCs) to `0x7FFFFFFF`. |
| `PhysicalDiaries_Native` | — (native declarations) | `UpdateDiaryFromEvent(string json)`; legacy `UpdateDiaryForActor(int formId)` |
| `PhysicalDiaries_MCM` | MCM quest (`SKI_ConfigBase`) | Settings, Daily Writers, Never Write and Maintenance pages. See [CONFIG_AND_MCM.md](CONFIG_AND_MCM.md). |

## Native functions

All registered in `PapyrusAPI::RegisterFunctions`.

| Papyrus class.function | C++ | Called from |
|---|---|---|
| `PhysicalDiaries_Native.UpdateDiaryFromEvent(String)` | `UpdateDiaryFromEventWrapper`: parses `actorFormId` from the event JSON, then `UpdateDiaryForFormID` (clears stolen volumes, then `UpdateDiaryForActorInternal`) | EventListener |
| `PhysicalDiaries_Native.UpdateDiaryForActor(int)` | `UpdateDiaryForActorWrapper` → `UpdateDiaryForFormID`. Legacy, kept for older listener scripts; wrong for FormIDs ≥ `0x80000000` | Nothing in SNPD |
| `PhysicalDiaries_MCM.*` (getters and setters for each setting, `IsWritingOn` (Ink & Quill there, its writing on), `CheckWritingKey` (Ink & Quill's `CheckKey`: "" or why a key won't act while writing), `RegenerateTextsOnly`, `ResetAllDiaries`; `GetNpcSetting`/`SetNpcSetting(key)` for `[NpcDiaries]`, and for `SkyrimNetDiaries` / `SkyrimNetDayBoundary`, routed to SkyrimNet's config through `NpcDiaries::Get/SetSkyrimNetDiarySetting`; `RefreshSkyrimNetSettings` on MCM open; `IsDailyWriter`, `AddDailyWriter`, `GetDailyWriterNames`, `RemoveDailyWriter` for the save's daily writers; `IsNeverWrite`, `AddNeverWrite`, `GetNeverWriteNames`, `RemoveNeverWrite` for the Never Write NPCs, `AddNeverWriteFaction(editorId)`, `GetNeverWriteFactions`, `RemoveNeverWriteFaction` for its factions, all through `NeverWrite`) | `MCM_*` | MCM |

SNPD also calls SkyrimNet's Papyrus natives from C++ (`DispatchStaticCall`) for [NPC diaries](NPC_DIARIES.md): `SkyrimNetApi.GenerateDiaryEntry(Actor)`, `SkyrimNetApi.GetConfigBool` for SkyrimNet's global AI toggle, diary switch and day boundary (the result arrives through an `IStackCallbackFunctor`), and `SkyrimNetApi.PatchConfig` when the MCM changes the last two.

The `SkyrimNetDiaries_API` script (`IsDiaryStolen`, `GetDiaryTheftStatus`, `SetTheftCleared`) was removed on 2026-09-27: nothing in SNPD called it once the decorator went native, and its `.pex` never shipped in a release up to v1.1.0, so no other mod could have relied on it. Other mods see theft state through SkyrimNet's `snpd_diary_stolen` decorator.

### Adding or changing a native (all four steps, every time)

1. Write the C++ function and register it in `RegisterFunctions` under the right class name.
2. Declare it `Native` in the matching `.psc`.
3. **Compile the `.pex`** and make sure it lands in `Scripts/` (see [DEVELOPMENT.md](DEVELOPMENT.md#papyrus)).
4. **Ship both `.psc` and `.pex`** (check the release archive).

If any step is skipped, the build is still clean and the failure appears only at runtime, as Papyrus log errors ("Cannot open store for class…", "could find no matching static function…") with the call returning None. That is how the theft feature went unnoticed as broken from v1.0.0 until 2026-09-26: `SkyrimNetDiaries_API.psc` lived in a folder the compiler searched for imports but the project never built from, so `Decorators` compiled and `SkyrimNetDiaries_API.pex` was never produced. Removing a native is the same in reverse: drop the registration **and** the declaration, and recompile.

**A string a native receives may not have the casing the script wrote.** Papyrus strings are `BSFixedString`s from the game's string cache, which ignores case and keeps the casing first stored: if another script (or SkyrimNet's `"enabled"` config key) stored `"enabled"` first, the MCM's `GetNpcSetting("Enabled")` receives `"enabled"`. Compare string keys ignoring case. Until 2026-11-08 (2.0.2 and earlier) `FindNpcSetting` compared exactly, so on some load orders "NPCs Write Diaries" read as off and couldn't be turned on, and with it no NPC wrote, daily writers included.

## Inter-plugin API (SKSE messaging)

For other SKSE plugins, such as TTS or reading mods, that want a diary's text. **SeverActions uses it for its book-reading action**, so treat it as a contract: don't change result codes, layout or output without a version bump. Declared in `include/SkyrimNetPhysicalDiariesAPI.h` (`SNPD_API_VERSION = 3`). All three queries are synchronous: the struct is filled in before `Dispatch` returns. Callers dispatch to `"SkyrimNetPhysicalDiaries"`, the DLL's declared plugin name (kept when the file became `PhysicalDiaries.dll` in 2.0: [ARCHITECTURE.md](ARCHITECTURE.md#names)); SNPD's single `RegisterListener(OnMessage)` receives it (a 2026-09-27 review claimed that listener only hears SKSE; SeverActions shows otherwise).

| Message | Struct | Returns |
|---|---|---|
| `'SNPD'` `SNPD_QUERY_BOOK` | `SNPDBookQuery` | Whole rendered volume (font-tagged) plus entry count, volume number, total volumes. The player's journals answer like diaries, titled `JournalTitle`; volume number and total count within the book's kind (diary or journal) |
| `'SNPE'` `SNPD_QUERY_ENTRY` | `SNPDEntryQuery` | One entry by index (−1 = last) |
| `'SNPA'` `SNPD_QUERY_ALL_ENTRIES` | `SNPDAllEntriesQuery` | Every entry, packed as null-separated strings, plus a count of any that did not fit |

Detecting and reading one of SNPD's books: send the query for any book (it's an in-memory lookup; don't filter by title, titles are localized), then check `isDiaryBook`:

```cpp
using namespace SkyrimNetPhysicalDiaries_API;

SNPDBookQuery query{};
query.apiVersion = SNPD_API_VERSION;
query.bookFormId = book->GetFormID();
SKSE::GetMessagingInterface()->Dispatch(SNPD_QUERY_BOOK, &query, sizeof(query), "SkyrimNetPhysicalDiaries");

if (query.isDiaryBook) {
    // query.text: the whole rendered volume (font-tagged); entryCount, volumeNumber, totalVolumes.
    // query.resultCode: Success, or NoEntries (every entry removed).
}
```

Result codes: `Success`, `NoEntries` (the volume has no entries: the "all entries removed" page, or a journal's blank one, detected by `<!-- SNPD_EMPTY -->`), `NotADiary`, `IndexOutOfRange`. Buffers are fixed-size arrays in the structs; text is cut off to fit.

Implementation notes:
- Answers come from **`cachedBookText`** (in memory, refreshed when the book is opened), not from SkyrimNet. Dispatch from the game thread; `books_` is read without a lock.
- Entry text is font-tagged in all three queries, without Ink & Quill's bookmark tags (`StripBookmarks`; the book menu's text has one at each entry's start). `&`, `<` and `>` in the prose are escaped in the book text and turned back (`UnescapeMarkup`) before being returned, so callers get the prose as before.
- Entry queries split the rendered text on `kPageBreak` (`BookText.h`) and assume entries start at page 2. Changing the layout in `FormatDiaryEntries` breaks them. See [BOOK_TEXT.md](BOOK_TEXT.md#rendering-formatdiaryentries).
- `SNPD_QUERY_ALL_ENTRIES` on a volume whose entries were all removed returns `Success`, `isValid = true`, `entryCount = 0` (not `NoEntries`). An entry that doesn't fit the buffer is skipped and counted in `truncatedCount`; a later, shorter one may still be packed.
- Callers should just send the query; the header's old advice to pre-filter by the English title is gone.

## ModEvents

| Event | Direction | Payload |
|---|---|---|
| `SkyrimNet_DiaryCreated` | SkyrimNet → SNPD | `strArg` = JSON containing `actorFormId` |
| `PhysicalDiary_Shared` | SNPD → anyone | The player took a diary from an NPC through the dialogue trade menu (e.g. a follower's inventory), not by stealing: `strArg` book name, `numArg` actor FormID (float), sender = actor. See [THEFT.md](THEFT.md). |
