# Headless multiplayer batches

See [Multiplayer identities and saves](multiplayer-persistence.md) for character identity and the persistence plan.

## 1. Transport and process lifecycle

Game builds now default to `BUILD_OPENMW_SERVER=ON`. Provide a GameNetworkingSockets 1.6.1 or newer package. The server uses a separate target in the existing solution and links the network library without the game executable or renderer. The transport initializes once per process. The server listener and its connection state have their own lifetime. The front end pumps both from one thread.

### 7I. Remote connections

- The default listener is 127.0.0.1 on UDP port 25565. Set `bind=192.168.1.20` in the server config using an address on the host, or pass `--bind 0.0.0.0` to listen on all IPv4 interfaces. The command line takes precedence. A private game has no listener.
- The headless console prints a fresh invite on each remote start. Anyone with the code and matching content can join, so keep the console output private. In a menu script, use `NetworkService:Host(port, cell, worldId, chooseCharacter, bindAddress)` and read `NetworkService:GetInviteCode()` once connected. Guests use `NetworkService:Join(address, port, chooseCharacter, inviteCode)`. Supply a numeric address and a separate port. Localhost connections to an externally bound listener also need the invite.
- Protocol 16 carries TLS 1.3 records over reliable GameNetworkingSockets messages. The invite includes the server public key fingerprint and a random admission token. The client checks the fingerprint before identifying itself. The server verifies the client's key and the token before releasing any character list. A client key identifies a remote account across server restarts. See [securechannel.cpp](../components/network/securechannel.cpp).
- Test a separate client with `openmw-server-test --join IP CONFIG PROFILE` and supply the invite on standard input. Use a dedicated test profile. The client reads the port and ordered content from CONFIG. The normal world test checks duplicate keys, invalid invites, server restarts, separate rosters and replicated state.
- Direct IP requires a reachable UDP endpoint. The engine does not change firewall or router settings. Browser discovery, relays and NAT traversal are outside this batch.

For the current Windows checkout, the separate release-only vcpkg prefix uses GameNetworkingSockets 1.6.1 with the `core` feature. The registry revision is `13e97b5495758e7e98b080b21bfd6a549c76a8e3`. The local port overlay passes `-DProtobuf_USE_STATIC_LIBS=ON` so the transport links to the static Protobuf package. This leaves the client dependency tree in its existing location. [GameNetworkingSockets Windows build instructions](https://github.com/ValveSoftware/GameNetworkingSockets/blob/v1.6.1/BUILDING_WINDOWS_MANUAL.md)

```powershell
$networkPrefix = Join-Path $PWD 'MSVC2026_64/nox-network-vcpkg/installed/x64-windows-static-md-release'
cmake -S . -B MSVC2026_64 -DBUILD_OPENMW_SERVER=ON -DBUILD_TESTING=ON "-DGameNetworkingSockets_ROOT=$networkPrefix"
cmake --build MSVC2026_64 --config RelWithDebInfo --target openmw-server openmw-server-test
ctest --test-dir MSVC2026_64 -C RelWithDebInfo -R '^openmw-server-' --output-on-failure
& MSVC2026_64/RelWithDebInfo/openmw-server.exe --port 25565
```

The existing Visual Studio 2026 `RelWithDebInfo|x64` build passed for both executables. The connection test and a separate-process run each admitted two compatible clients and rejected a third with a mismatched protocol version. The separate server also shut down cleanly on a console break. The server executable has no Qt, MyGUI, OSG, SDL, OpenGL, or OpenAL imports.

## 2. Dedicated world and first gameplay action

The dedicated process can load a named interior from an ordered TES3 content set. The session selects the lowest resolved placed reference ID for an unlocked, untrapped, unscripted swinging door. New worlds start with the door closed. Resumed worlds restore its state and revision from the saved database. The port-only mode still exercises the transport without a world.

The server sends the door state on join. Protocol 7 activation requests carry an opaque target ID, the observed revision and a sequence number. The server resolves the actor from the connection and validates reach and revision before running SERVER rules. Only the initiating client receives the result. A successful standard action also broadcasts a new snapshot. A joining client receives the latest committed revision.

```powershell
$content = 'C:/Steam/steamapps/common/Morrowind/Data Files/Morrowind.esm'
$cell = 'Balmora, Guild of Fighters'
& MSVC2026_64/RelWithDebInfo/openmw-server.exe --port 25565 --content $content --cell $cell
```

In a second shell, the headless client harness can exercise the door over UDP.

```powershell
& MSVC2026_64/RelWithDebInfo/openmw-server-test.exe 25565 'C:/Steam/steamapps/common/Morrowind/Data Files/Morrowind.esm' 'Balmora, Guild of Fighters'
```

The existing RelWithDebInfo build passed for OpenMW, the server, and the harness. The generated TES3 fixture passed the world test, including selection of a swinging door over a teleport door. A standalone process also loaded reference `56722` from the installed Morrowind content and replicated its open and closed revisions to two clients. Duplicate and competing requests, late join, and content and protocol mismatch checks passed. The executable still has no renderer or UI library imports.

The client's view in this batch is the headless test harness. A full server world will need player state and persistence. The graphical client will need to map a received revision onto its door animation.

### Content formats

The door loader lives in [`components/esmloader/interiordoor.cpp`](../components/esmloader/interiordoor.cpp). It detects the container format with `ESM::readFormat` and returns the resolved engine reference. The executable supplies the reference and the content manifest digest to the session, which replicates door revisions.

The headless door loader now uses the existing TES3 readers and master resolution to apply ordered cell and door overrides. Use the [client loader](../apps/openmw/mwworld/esmloader.cpp) and [game-format detection](../components/esm/gameformat.hpp) as the reference when expanding to more formats and world features. Provide the VFS and other services explicitly when sharing their logic with a headless process.

Add one ESM4-family door test, then validate other game variants individually. Oblivion and Skyrim share the TES4 container signature. Header, master, and game-format information determines how their cells, placed references, and door records are interpreted. The current TES3 slice uses the full resolved 32-bit reference as its door ID. Future world sessions can map content references to opaque session entity IDs.

NetworkService starts an embedded server and attaches the host player through an in-process socket pair. The Multiplayer menu is still pending.

### Ordered content and admission

The headless executable accepts `--config server.cfg` with OpenMW-style repeated `data=` and `content=` entries. Relative data paths are relative to the config file. With no data entries, the server searches beside the config file. Later data directories have lookup priority. Content entries load in their listed order, and masters must precede dependents. An embedded host uses the active launcher's ordered content, except for the implicit builtin.omwscripts.

```ini
data="C:/Steam/steamapps/common/Morrowind/Data Files"
content=Morrowind.esm
content=Tribunal.esm
content=Bloodmoon.esm
cell=Balmora, Guild of Mages
cell=Ald-ruhn, Guild of Mages
fallback-archive=Morrowind.bsa
port=25565
```

Repeat `cell=` or `--cell` for each cell. The first is the spawn cell. Each cell needs collision data. To test adjacent Morrowind exteriors, replace the two guild entries with `cell=Esm3ExteriorCell:-3:-2` and `cell=Esm3ExteriorCell:-2:-2` on separate lines. The server loads the configured terrain and placement data at startup and builds secondary physics scenes on demand. Walking stops at the boundary of the configured area.

For interiors, use their names. An embedded host can pass the same ordered list to `OpenMW.Services.NetworkService:Host(25565, {"Balmora, Guild of Mages", "Ald-ruhn, Guild of Mages"})`. A loaded destination must also have a valid portal or transport route for players to travel there.

Run `openmw-server-test --travel server.cfg` with the two guilds above. The test puts a funded player next to the guide in the first cell, selects the second cell through dialogue, accepts the fare and checks jumping and landing at the destination. Reverse the cell lines to test the return route. This runs in memory without a saved world.

Start with `openmw-server --config server.cfg`. Use the printed UUID with [the resume options](multiplayer-persistence.md#start-and-resume) to reopen that world. The headless clients can exercise the same world with `openmw-server-test 25565 --config server.cfg`. The server's `--port` option can override the port in the config.

The handshake compares the SHA-256 digest of a versioned manifest before sending a world snapshot or enabling gameplay messages. Each manifest entry encodes the normalized logical filename and the SHA-256 digest of the resolved file bytes, in load order. Equivalent installations can use different directory paths. Both reordered plugins and modified bytes under the same filename cause a content mismatch. The handshake currently reports the mismatch as a whole. Per-file diagnostics can compare bounded manifest details later.

The manifest includes the bytes of the selected content files and declared multiplayer sources. A changed source also changes the saved world's content fingerprint, so keep the matching scripts with a world. Other assets and ordinary single-player or menu script sources are outside that check.

The existing RelWithDebInfo build passed for the client and server. The network fixture admitted matching clients, rejected a same-name plugin changed by a higher-priority data directory, and rejected a reordered list. It also verified a door override that references a master. The standalone server loaded Morrowind, Tribunal, and Bloodmoon from a config, replicated the Balmora door, and rejected a server config with Tribunal before Morrowind.

### Authoritative player movement

Protocol v4 introduced runtime actor IDs. Protocol v5 paired the actor with a server-assigned character and world. Protocol v6 adds private character selection before admission. The server sends existing actors on join and broadcasts spawn, movement, and removal. A client sends a sequence number and bounded direction axes. The server identifies the actor from the connection and consumes at most one input per 50 ms tick. It ignores stale sequences and broadcasts the resulting position and applied sequence. Each input requests one step, so lost or absent input leaves the actor stopped.

Positions are integer X/Y coordinates in the headless world slice, starting at the origin for new characters and resuming at the last saved position for returning characters. The server limits speed, normalizes diagonal step length, and bounds coordinates. Collision, height, and presentation will need the game world's movement services. [Actor types](../components/network/actor.hpp) · [Actor messages](../components/network/actorprotocol.hpp)

## Multiplayer Luau environments

See the [batch 2 checkpoint](multiplayer-persistence.md#checkpoint-after-revised-batch-2) for current VM boundaries and the proposed client and server lifecycle hooks to review before persistence bindings.

Add a .omwscripts file to the ordered content list on both sides. Place the source files relative to that manifest's directory. Ordinary MENU or GLOBAL entries can remain in the same file.

~~~text
SERVER: scripts/example/server.v2.lua
SERVER_MODULE: scripts/example/rules.lua
CLIENT: scripts/example/client.v2.lua
CLIENT_MODULE: scripts/example/view.lua
SHARED: scripts/example/util.lua
~~~

- The graphical application starts CLIENT before loading. Admission starts a session scope inside that VM. Disconnect releases that scope while the menu continues running. SERVER starts with the world and can run without players. The transport-only listener has no VM.
- Peers need matching ordered content, the same manifest, and identical CLIENT, CLIENT_MODULE and SHARED sources. A joining player can omit SERVER and SERVER_MODULE files. The host needs all five kinds. Saves retain the original full source digest, so changing private server code still affects restoration. No code is downloaded.
- Use `require("scripts.example.util")` to load a declared module. SHARED is available across packages. CLIENT_MODULE and SERVER_MODULE are private to the declaring manifest and role. Modules return a value and are cached once per scope. Entry points cannot be imported.
- The network adapter reads loose files relative to the manifest. The reusable loader also accepts a mounted VFS for application use. `RunService.Role` and `RunService.Stopping` work independently of networking.
- The service tables are read-only. There are no menu, UI, VFS, legacy package, raw socket or persistence bindings in the session scopes. `ContentService.HasFile` checks the ordered content names. `MultiplayerService.Role` is Server or Client. Both roles get `WorldId` and `Stopping`. The client also gets `CharacterId`.
- Server `PlayerJoined` and `PlayerLeft` receive character UUIDs. Server `RunService.Heartbeat` receives a fixed 0.05 seconds after each simulation tick. Client `RunService.PreRender` and `OpenMW.Events.OnFrame` name the same event and receive the frame duration. Use `:Connect(callback)` and `:Disconnect()`. Session callbacks have no widget lifetime.
- A failing entry point fails startup. An event callback that fails is logged and disconnected. The current limits are 1 million VM instructions per entry or callback, 32 MiB of VM memory per role, 256 listeners per event and 256 source files totaling at most 16 MiB. The per-file limit is 4 MiB including manifests.

[Declaration loader](../components/luav2/bundle.cpp) · [Runtime](../components/luav2/runtime.cpp) · [Execution tests](../apps/openmw_server/testscripting.cpp)

## Future Luau gameplay hooks

Use C++ for connections, schema validation, player identity, object resolution, scheduling, and committing changes safely. Expose admitted players and validated requests to server Luau at a defined simulation phase. Give scripts the information they need to make a gameplay decision, and let them return a bounded decision or typed intent. Publish committed outcomes to client Luau through its own capabilities. Keep peer handles, raw packets, and global socket callbacks inside C++.

SERVER now decides ordinary door activation. Extend Luau control as each mechanic gets a tested engine operation. Keep legacy callbacks on their existing schedule and make the Lua API v2 entry points opt-in. [Migration plan](luau-client-server-migration.md)
