# Multiplayer identities and saves

## Direction

Use one authoritative simulation for a dedicated server, a game hosting friends, and eventually a private single-player world. The embedded host connects as a player. Grant administration separately. A dedicated world must load, run or pause, and save with zero players. A private game could use direct in-process communication later.

Keep rendering, screenshots, and menu state in the client. The application decides when to start and stop a server. Server policy covers remote access, capacity, empty-world pause, autosave, administrators, character transfer and shutdown when the host leaves. Use the same persistence code regardless of which executable is running.

## Identity batch

| Key | Meaning | Lifetime |
| --- | --- | --- |
| AccountId | Local profile for the loopback prototype | Reused across client launches |
| WorldId | A particular world, independent of content, address and cell | Generated for a new world, retained when restoring its identity |
| CharacterId | A particular character, independent of name and live actor | Server assigns a default per account in a world |
| ActorId | An active simulation actor | New on each admission, local to the running simulation |

The first three are distinct C++ UUID types. The client reads or creates `multiplayer-account.id` in the configured OpenMW user-data directory on first multiplayer use. Two local players need separate user-data directories. Copying the file copies the identity. Preserve an unreadable file for recovery. The headless executable needs no player profile.

Protocol v5 validates the version, ordered content fingerprint and account UUID before admitting a player. The server rejects a second live connection for the same account in a world. Only the joining client receives its world, character and actor assignment. Actor replication uses runtime IDs. Disconnection releases the actor and input sequence. Reconnecting to the same running world reuses the character. The port-only transport test has no world or character.

An account UUID is a client claim. Keep the prototype on loopback. Before admitting remote users, establish authenticated identities and bind character access to them. Never grant privileges based on a claimed UUID. Decide how profiles can move or be recovered.

[WorldSession](../components/network/worldsession.hpp) accepts a restored `WorldIdentity` containing the world ID and default characters, separate from the list of connected actors. Only the local profile ID is on disk today. Starting a server currently creates a fresh world, even with identical content. The next batch must persist the world ID and roster. Character selection, multiple characters per account in one world, and character stats are future work.

## What to save

| Scope | Examples |
| --- | --- |
| World | Time, weather, RNG state, modified cells, doors, containers, NPCs, dropped objects, generated records and counters, shared quests, globals and world scripts |
| Character | Name, appearance, race, class, birthsign, attributes, skills, experience, inventory, equipment, known spells and portable script data |
| Character in a world | Position, cell, exploration, personal quests, faction progress, dispositions, crime, Mark, followers, property, object references and world-specific character script data |

Treat this as an initial split. Game rules decide which quests are personal, shared or party-wide, and what happens when a personal quest changes a shared NPC or world object. For example, a character may bring newly earned skills back from a friend's game while resuming their original position and faction rank at home.

## Storage plan

Use the configured OpenMW user-data directory (including `--user-data` overrides). Leave the existing single-player saves intact. A possible directory layout for a later batch is shown below. Names and file formats remain open.

```text
<user-data>/
    multiplayer-account.id
    saves/                       existing .omwsave slots
    multiplayer/
        worlds/<world-id>/
            manifest
            world
            characters/<character-id>/
                character
                progress
            backups/
        exports/<character-id>/
```

Record format version, content manifest, world ID and roster. Keep the authoritative copies of all characters with the server world, including offline players. Save on a consistent simulation boundary. Commit the world and character changes together so a crash during a trade cannot duplicate or lose items. Keep a recoverable previous snapshot. Checkpoint periodically, on disconnect and on shutdown. Moving a complete hosted world to a dedicated process should preserve the roster. Cloning an independent world should allocate a new world ID.

## Existing saves

An OpenMW save spans multiple subsystems. Start with [StateManager](../apps/openmw/mwstate/statemanagerimp.cpp), [World](../apps/openmw/mwworld/worldimp.cpp), [Player](../apps/openmw/mwworld/player.cpp), [ESMStore](../apps/openmw/mwworld/esmstore.cpp) and [LuaManager](../apps/openmw/mwlua/luamanagerimp.cpp). The engine treats the Player NPC specially. The PLAY record references a cell and dynamic records. Other records carry journal, dialogue, crime, maps, script state and queued events. The current save path also expects a live player and UI.

Offer new worlds and a one-way import from an existing .omwsave into a new world with the original character linked to the importing account. Preserve the source slot. Resolve generated records before rebuilding references. Later consider exporting a compatible world snapshot plus a selected character into a conventional single-player slot. Keep this separate from transferring just one character into a different world.

## Transfers and scripting

- Support server-only characters, one-way imports, and portable import/export as separate server policies. A server retains authority after admission. Offline copies can be edited or replayed, so unrestricted transfers suit trusted groups.
- Start with exact ordered content matches. Extend manifest coverage to relevant resolved scripts and assets before relying on it for compatibility. Later validate individual dependencies, remap generated IDs and package custom classes, spells, enchantments and items with their dependencies.
- Define game-specific rules for quest items, duplicate unique items, world-bound references, temporary effects and conflicting progression. Preserve the destination world's local progress when returning. Decide between copying and transferring before allowing overwrites.
- Give API v2 scripts explicit world, character and character-in-world persistence scopes. Plan for validation, schema migrations and transfer hooks. Keep identity checks, reference resolution and atomic writes in C++.
- Legacy mod state can contain arbitrary references to a single player and world. Disabling legacy scripts in multiplayer is an option for later discussion. No such restriction has been applied. Decide how to handle saves that depend on those scripts before importing them.

## Next batches

1. Save and restore a world with zero players. Verify stable IDs across restart and moving a world between dedicated and embedded hosting.
2. Save character state and support multiple characters per account with server-validated selection.
3. Save per-world character progress. Exercise reconnects, rollback and item transfers.
4. Import a conventional OpenMW save without modifying the original.
5. Implement controlled character transfers and dependency remapping.
6. Expose scoped persistence to Luau and test game-specific policies.
