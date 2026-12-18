# Multiplayer identities and saves

## Direction

Use one authoritative simulation for a dedicated server, a game hosting friends, and a private single-player world. The embedded host connects as a player. Grant administration separately. A dedicated world must load, run or pause, and save with zero players. Since 7H a private game uses an in-process socket pair and the same server database. New worlds are separate from legacy save files.

Keep rendering, screenshots, and menu state in the client. The application decides when to start and stop a server. Server policy covers remote access, capacity, empty-world pause, autosave, administrators, character transfer and shutdown when the host leaves. Use the same persistence code regardless of which executable is running.

## Identity batch

| Key | Meaning | Lifetime |
| --- | --- | --- |
| AccountId | Local UUID or authenticated remote key identity | Reused across client launches |
| WorldId | A particular world, independent of content, address and cell | Generated for a new world, retained when restoring its identity |
| CharacterId | A particular character, independent of name and live actor | Server creates one UUID per character within a world |
| ActorId | An active simulation actor | New on each admission, local to the running simulation |

The first three are distinct C++ UUID types. The client reads or creates `multiplayer-account.id` in the configured OpenMW user-data directory on first multiplayer use. Two local players need separate user-data directories. Copying the file copies the identity. Preserve an unreadable file for recovery. The headless executable needs no player profile.

Protocol 16 checks content and account identity before returning a roster. The server rejects a second live connection for the same account in a world. Only the joining client receives its world, character and actor assignment. Actor replication uses runtime IDs. Disconnection releases the actor and input sequence. Reconnecting to the same running world reuses the character. The port-only transport test has no world or character.

Private and embedded hosts continue to use the existing local account UUID. Guests on an externally bound listener use a separate identity derived from their Ed25519 public key. The private seed is stored in `multiplayer-account.key` in the guest profile. Preserve it when moving profiles or backing up the account. Anyone with a copy can access that account given a valid invite. A missing key creates a new account on the next remote join. Never replace an unreadable key automatically. Local UUID claims cannot select remote accounts.

[WorldSession](../components/network/worldsession.hpp) accepts a restored `WorldIdentity` containing the world ID, character lists and world positions, separate from the list of connected actors. World saves retain the ID and roster even when every player disconnects. A new world always gets a new UUID, even with identical content. Stats, inventory and progression depend on gameplay systems outside the current simulation.

## What to save

| Scope | Examples |
| --- | --- |
| World | Time, weather, RNG state, modified cells, doors, containers, NPCs, dropped objects, generated records and counters, shared quests, globals and world scripts |
| Character | Name, appearance, race, class, birthsign, attributes, skills, experience, inventory, equipment, known spells and portable script data |
| Character in a world | Position, cell, exploration, personal quests, faction progress, dispositions, crime, Mark, followers, property, object references and world-specific character script data |

Treat this as an initial split. Game rules decide which quests are personal, shared or party-wide, and what happens when a personal quest changes a shared NPC or world object. For example, a character may bring newly earned skills back from a friend's game while resuming their original position and faction rank at home.

## World persistence

Both hosting modes use [WorldStore](../components/network/worldstore.cpp) and the OpenMW user-data directory. Keep the server and game on separate user-data paths for isolated tests. Existing single-player saves remain in place.

~~~text
<user-data>/
    multiplayer-account.id
    saves/
    multiplayer/
        worlds/<world-id>/
            world.sqlite3
            previous.sqlite3
~~~

### Start and resume

- A content-backed server creates a world and prints its UUID at startup. Supply the same ordered content and interior cell to resume. The port-only transport test has no world.
- Run `openmw-server --config server.cfg --world <uuid>` or put `world=<uuid>` in the server config. An explicit command-line ID takes precedence. The default directory comes from OpenMW's platform paths. Use `--user-data <directory>` to override it.
- An embedded host uses `NetworkService:Host(port, cell)` for a new world and `NetworkService:Host(port, cell, worldId)` to resume. After the `Connected` event, `NetworkService:GetWorldId()` gives the current UUID to the host and joined clients. No account IDs or paths are exposed.
- Stop the server before moving the entire UUID directory to another installation under `multiplayer/worlds/`. Keep the ID when moving. Use the same account profile to resume the same character. Creating an independent clone would require a new world ID.

### Character selection

- By default the client requests the last played character. If the list is empty it requests a character named `Player`.
- To choose manually, pass true as the last argument of `NetworkService:Join(address, port, true)` or `NetworkService:Host(port, cell, worldId, true)`. Use nil for a new world ID.
- On `CharactersReady`, read `GetCharacters()`. Each read-only entry has Id, Name and IsDefault. Call `SelectCharacter(id)` or `CreateCharacter(name)`. Creation selects the new character. The server allows up to 16 characters per account per world, with distinct case-sensitive names of 1–64 UTF-8 bytes.
- The server reserves the account for two minutes while choosing. It looks up the requested ID only in that account's roster. An unknown or foreign ID, duplicate name or full list triggers `CharacterRejected`. Retry within the original deadline. Malformed packets end the connection.
- `Connected` fires after assignment. `GetCharacterId()` then returns the character UUID. To switch, reconnect with manual selection enabled. No character picker UI is installed.

### First visit with an existing character

Revisit once more gameplay and [SERVER MWScript](server-mwscript.md) behavior has moved into Luau, especially quest initialization and character generation.

Today, an existing character without a saved position in the destination world uses that world's starting cell. For a standard Morrowind world this is the Seyda Neen exterior (`Esm3ExteriorCell:-2:-9`). The server finds a standing position and skips character generation. There is no dedicated arrival sequence for visitors.

Expose three cases to SERVER Luau so each game can decide how to handle entry. A possible hook is `PlayerService.CharacterEnteringWorld`. The name and signature are still open.

- **New character** — run the game's character creation sequence.
- **Existing character, first visit** — keep portable progress and equipment. Let the game's scripts choose a safe arrival point and initialize any required local state once.
- **Returning character** — resume that character's position and script state in this world. Reconnecting must not repeat arrival rewards.

The destination world stays authoritative. If an NPC is dead or a quest is no longer possible, the player accepts those consequences. Never revive NPCs or rewind quests to accommodate an arriving character.

For Morrowind, decide how to handle characters who left before finishing generation, menu permissions, the package for Caius Cosades and related journal entries. Test first arrival, rejoining and loading a snapshot from before the character's first visit. Check that these paths cannot duplicate quest items or reset shared progress.

### Format 3

The `world` table stores the format version, UUID, cell and ordered SHA-256 content fingerprint. `content` lists the logical filenames in load order. `doors` stores the selected door's reference, revision and open flag. `characters` stores each account's ordered character IDs, names and world-local X/Y positions. Slot zero identifies the last played character. Live actors, network connections and movement sequences stay out of the save.

On first resume, a validated format 1 or 2 world is backed up and upgraded in a transaction. Format 1 characters keep their UUIDs, receive the name Player and start at the origin. Format 2 retains the full roster and positions. Older binaries cannot resume format 3 worlds. Both ends of a connection still use protocol v6.

The server acquires an exclusive SQLite lock for its lifetime. Creation uses a transaction and requires no connected player. Roster changes and accepted door changes commit before replication. The server saves positions for moving actors in one transaction per simulation tick with inputs. Measure disk latency before scaling this up. There is no pending world state to flush at disconnect or shutdown. Keep related changes in one transaction when adding multi-object operations such as trades.

A successful resume backs up the validated database to `previous.sqlite3` before accepting players. This is the state at the start of the latest resumed session. Missing, busy, corrupt or incompatible worlds fail to open. Keep a damaged file for diagnosis. To recover, stop hosting, archive the whole directory and restore the previous database as `world.sqlite3` in a clean directory with the same UUID. There is no automatic rollback.

### Scoped records

[Persistence](../components/persistence/store.hpp) shares the engine's SQLite connection. The network adapter still handles the world manifest, characters and simulated door. Its `data()` method gives C++ callers a view over scoped storage for the lifetime of that world store.

- The `namespaces` table identifies a game or script by domain and case-sensitive name. Game and script records remain separate even with identical names. Namespace versions are positive integers independent of the world format and value encoding.
- The `records` table addresses each value by namespace, scope, subject and key. One database represents one world. World records use an empty subject. Character and character-world records use the same stable character ID with different scopes. Object records use a persistent object ID. Callers resolve IDs and permissions before using the store.
- Register a new namespace with its starting schema. For existing data, check `version()` and run `migrate()` with the saved schema and a higher target version. The callback uses the old schema, can iterate `keys()`, and commits changes and version together. A thrown exception rolls both back. Stale callers cannot read or write data. Separate writes can be grouped with `transaction()`.
- [Encoding 1](../components/persistence/serialization.cpp) stores null, booleans, signed 64-bit integers, finite doubles, byte-preserving strings, arrays and string-keyed maps. Missing keys differ from stored null. Each record allows 1 MiB encoded, 32 nesting levels and 65,536 values. The server validates stored payloads before replacing the previous backup.
- These are C++ facilities. Future script bindings must restrict namespace and subject access to the calling script and its execution environment. Character scope distinguishes transfer candidates. No automatic cross-world transfer occurs.

## Existing saves

An OpenMW save spans multiple subsystems. Start with [StateManager](../apps/openmw/mwstate/statemanagerimp.cpp), [World](../apps/openmw/mwworld/worldimp.cpp), [Player](../apps/openmw/mwworld/player.cpp), [ESMStore](../apps/openmw/mwworld/esmstore.cpp) and [LuaManager](../apps/openmw/mwlua/luamanagerimp.cpp). The engine treats the Player NPC specially. The PLAY record references a cell and dynamic records. Other records carry journal, dialogue, crime, maps, script state and queued events. The current save path also expects a live player and UI.

Offer new worlds and a one-way import from an existing .omwsave into a new world with the original character linked to the importing account. Preserve the source slot. Resolve generated records before rebuilding references. Later consider exporting a compatible world snapshot plus a selected character into a conventional single-player slot. Keep this separate from transferring just one character into a different world.

## Transfers and scripting

- Support server-only characters, one-way imports, and portable import/export as separate server policies. A server retains authority after admission. Offline copies can be edited or replayed, so unrestricted transfers suit trusted groups.
- Start with exact ordered content matches. Extend manifest coverage to relevant resolved scripts and assets before relying on it for compatibility. Later validate individual dependencies, remap generated IDs and package custom classes, spells, enchantments and items with their dependencies.
- Define game-specific rules for quest items, duplicate unique items, world-bound references, temporary effects and conflicting progression. Preserve the destination world's local progress when returning. Decide between copying and transferring before allowing overwrites.
- Give API v2 scripts explicit world, character and character-in-world persistence scopes. Plan for validation, schema migrations and transfer hooks. Keep identity checks, reference resolution and atomic writes in C++.
- Legacy mod state can contain arbitrary references to a single player and world. Disabling legacy scripts in multiplayer is an option for later discussion. No such restriction has been applied. Decide how to handle saves that depend on those scripts before importing them.

## Checkpoint after revised batch 2

The [scripting migration](luau-client-server-migration.md) now takes precedence over the compatibility proposal below. The standalone role runtime is in [components/luav2](../components/luav2). The application startup migration is next.

The loopback prototype supports dedicated and embedded hosting, ordered content checks, persistent world and character selection, a replicated door and basic movement. Joining assigns a network actor. It does not load a conventional OpenMW game or start its player scripts. The format 3 scoped store is available to C++ only.

The [multiplayer Luau environments](headless-multiplayer.md#multiplayer-luau-environments) run with separate server and client VMs. RelWithDebInfo checks passed for the game, server, all three server tests, eight declaration checks and a Morrowind smoke test in both hosting modes. The next design task is to settle the v2 lifecycle before exposing persistence.

### Current VM boundaries

- [LuaManager](../apps/openmw/mwlua/luamanagerimp.hpp) passes the same `mLua` to the `LOAD`, `MENU` and `GLOBAL` script containers. [Player and object-local scripts](../apps/openmw/mwlua/luamanagerimp.cpp) use that same state. These contexts have distinct sandboxes, permissions and schedules within one VM.
- The [first-party title and pause entries](../files/data/client.omwscripts.in) run in the application CLIENT VM alongside [LoadingView](../apps/openmw/mwluav2/loadingview.hpp). They keep their UI when the network session ends.
- The [multiplayer adapter](../components/network/sessionscripts.cpp) starts SERVER with the world. The CLIENT session starts after character assignment and stops on disconnect. Each scope has its own module cache.
- Multiplayer currently leaves the normal script schedules intact. If a conventional local game is active, legacy gameplay scripts can still run there. Before connecting the network simulation to that world, decide how to prevent the same gameplay decision from running independently on each client.

### Proposed v2 direction

Keep two execution roles, client and server. Use services on the global `OpenMW` table to subscribe to lifecycle events. A role determines which operations a script can perform. A hook determines when it runs and which player, object or world it concerns. The following mapping is a proposal, with API names still open.

| Existing responsibility | Proposed role and timing |
| --- | --- |
| Startup, loading screens, title, pause and options | Client from application startup. Subscribe to content readiness, loading progress and menu changes, including before joining and after leaving. |
| Record changes during content loading | Server before world initialization. Give the client read-only content information when ready. |
| Global simulation | Server on world start, ticks, save and shutdown, including with zero players. |
| Player scripts | Client for local input, camera and HUD. Server for character admission, gameplay decisions and persistent changes. |
| Object-local scripts | Server for simulation and activation. Client for visible effects. Subscribe by stable object ID or filter and release subscriptions when the object leaves scope. |

Application startup moved to CLIENT in batch 3. See the [migration checkpoint](luau-client-server-migration.md#checkpoint-after-batch-3) before starting single-player SERVER work.

Use the same two roles for single-player with a local authority. Preserve the current compatibility path for existing single-player mods. Decide separately which legacy scripts, if any, are allowed in multiplayer. No legacy contexts have been disabled. Keep server and client authority separate even in one process.

Before binding persistence, trace startup through host or join, character selection, disconnect and rejoin. Verify that only the server commits gameplay changes, that each event fires once, and that a dedicated server needs no UI. Define how the engine identifies the calling mod and authorized subject for each storage request. A role alone cannot establish namespace access.

## Remaining batches

3. Expose scoped persistence to Luau with access checks.
4. Implement game-specific character state and progression, starting with Morrowind.
5. Import a conventional OpenMW save without modifying the original.
6. Implement controlled character transfers and dependency remapping.
