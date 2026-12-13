# Headless multiplayer batches

See [Multiplayer identities and saves](multiplayer-persistence.md) for protocol v6, character identity and the persistence plan.

## 1. Transport and process lifecycle

Enable `BUILD_OPENMW_SERVER` in CMake and provide a GameNetworkingSockets 1.6.1 or newer package. The server uses a separate target in the existing solution and links the network library without the game executable or renderer. The transport initializes once per process. The server listener and its connection state have their own lifetime. The front end pumps both from one thread.

The client sends a versioned hello over loopback. A world server responds with a private player assignment. A port-only server responds with a welcome. The server limits pending connections and expires incomplete handshakes. Direct Internet connections need server identity verification and a player admission policy.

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

The server sends the door state on join. Activation requests identify the door and the revision the client observed. The server applies requests at its 50 ms tick, commits the first request for a revision, and broadcasts the resulting snapshot. Stale or unknown requests receive the current snapshot. A joining client receives the latest revision, including any changes committed before it joined.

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

NetworkService can start the same server from OpenMW and attach a local client over loopback. The Multiplayer menu is still pending. Client and server will need independent world and Luau state when they share a process. The existing process-wide engine environment is a dependency to remove from the server path as world services are extracted.

### Ordered content and admission

The headless executable accepts `--config server.cfg` with OpenMW-style repeated `data=` and `content=` entries. Relative data paths are relative to the config file. With no data entries, the server searches beside the config file. Later data directories have lookup priority. Content entries load in their listed order, and masters must precede dependents. An embedded host uses the active launcher's ordered content, except for the implicit builtin.omwscripts.

```ini
data="C:/Steam/steamapps/common/Morrowind/Data Files"
content=Morrowind.esm
content=Tribunal.esm
content=Bloodmoon.esm
cell=Balmora, Guild of Fighters
port=25565
```

Start with `openmw-server --config server.cfg`. Use the printed UUID with [the resume options](multiplayer-persistence.md#start-and-resume) to reopen that world. The headless clients can exercise the same world with `openmw-server-test 25565 --config server.cfg`. The server's `--port` option can override the port in the config.

The handshake compares the SHA-256 digest of a versioned manifest before sending a world snapshot or enabling gameplay messages. Each manifest entry encodes the normalized logical filename and the SHA-256 digest of the resolved file bytes, in load order. Equivalent installations can use different directory paths. Both reordered plugins and modified bytes under the same filename cause a content mismatch. The handshake currently reports the mismatch as a whole. Per-file diagnostics can compare bounded manifest details later.

The manifest covers explicitly listed files, including `.omwscripts` declarations. The headless door loader skips script execution. Extend the manifest to effective gameplay scripts and assets resolved through the VFS as the server starts relying on them. Local paths, unused files, and presentation preferences can vary across clients. The server still validates gameplay requests and applies changes authoritatively.

The existing RelWithDebInfo build passed for the client and server. The network fixture admitted matching clients, rejected a same-name plugin changed by a higher-priority data directory, and rejected a reordered list. It also verified a door override that references a master. The standalone server loaded Morrowind, Tribunal, and Bloodmoon from a config, replicated the Balmora door, and rejected a server config with Tribunal before Morrowind.

### Authoritative player movement

Protocol v4 introduced runtime actor IDs. Protocol v5 paired the actor with a server-assigned character and world. Protocol v6 adds private character selection before admission. The server sends existing actors on join and broadcasts spawn, movement, and removal. A client sends a sequence number and bounded direction axes. The server identifies the actor from the connection and consumes at most one input per 50 ms tick. It ignores stale sequences and broadcasts the resulting position and applied sequence. Each input requests one step, so lost or absent input leaves the actor stopped.

Positions are integer X/Y coordinates in the headless world slice, starting at the origin for new characters and resuming at the last saved position for returning characters. The server limits speed, normalizes diagonal step length, and bounds coordinates. Collision, height, and presentation will need the game world's movement services. [Actor types](../components/network/actor.hpp) · [Actor messages](../components/network/actorprotocol.hpp)

## 3. Luau at the simulation boundary

Use C++ for connections, schema validation, player identity, object resolution, scheduling, and committing changes safely. Expose admitted players and validated requests to server Luau at a defined simulation phase. Give scripts the information they need to make a gameplay decision, and let them return a bounded decision or typed intent. Publish committed outcomes to client Luau through its own capabilities. Keep peer handles, raw packets, and global socket callbacks inside C++.

Start with the door decision and its outcome. Extend Luau control as each mechanic gets a tested engine operation. Keep legacy callbacks on their existing schedule and make the Lua API v2 entry points opt-in. [Scripting API and multiplayer plan](scripting-api-and-multiplayer-plan.md)
