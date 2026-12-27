# Oblivion support in Project Numidium

## Title preview status

The desktop client now reaches the interactive title with the original Oblivion data. The earlier inventory and proposed phases below describe the state before this implementation.

1. Choose **Add Oblivion…** on first run or under **Data Files**. Select `C:\Steam\steamapps\common\Oblivion\Data\Oblivion.esm`.
2. Check that **Oblivion** is the current content list. The launcher selects the master and six stock archives. It leaves optional plugins unchecked.
3. Choose **Launch Project Numidium**. After the engine splash, Escape or gamepad Start advances one movie at a time. The four startup videos lead into the animated IV logo, title music and looping map.

[Game selection](../files/data/scripts/numidium-v2/game.lua) dispatches to [Oblivion startup](../files/data/scripts/numidium-v2/oblivion/startup.lua). The [theme](../files/data/scripts/numidium-v2/oblivion/ui/theme.lua) registers the arrow cursor and five fonts from the VFS. The [title](../files/data/scripts/numidium-v2/oblivion/ui/title_screen.lua) supports Credits, Exit and a session-only title music toggle in Options. Continue, New, Load and Multiplayer remain disabled. TES4 content is indexed without starting a playable world or server.

The [title test](../scripts/test_oblivion_title.py) uses an isolated copy of the built resources. Run from the repository root after building.

```powershell
python -B scripts/test_oblivion_title.py --numidium build/msvc2026-x64/RelWithDebInfo/numidium.exe --data 'C:\Steam\steamapps\common\Oblivion\Data'
```

The full playback test passed at 960 × 720. Mouse and keyboard controls were exercised in the client. Gamepad Start was checked with a simulated event. Physical controller testing is still open. Morrowind startup passed, though the save-resume test hit animation assertions on two runs.

### Title buttons and confirmation dialogs

The [Oblivion theme](../files/data/scripts/numidium-v2/oblivion/ui/theme.lua) resolves these paths against the installed archives. The XML in `Oblivion - Misc.bsa` provided layout references. The following texture paths are relative to `textures/menus/` in `Oblivion - Textures - Compressed.bsa`.

| Use | Menu definition | DDS resources |
|---|---|---|
| Floating button hover | `menus/prefabs/button_floating.xml` | `dialog/dialog_selection_full.dds` and `dialog/dialog_selection_cut.dds` |
| Parchment and patterned frame | `menus/message_menu.xml` and `menus/prefabs/generic_background.xml` | `genericbackground/center_background.dds`, `edge_corners.dds`, `edge_horizontal.dds` and `edge_vertical.dds` in the same directory |
| Highlighted dialog choice | `menus/prefabs/focus_box.xml` | `focus/focus_center_x4.dds`, four edge strips, four corners and two bottom-right fades under `focus/` |

[Artwork](../files/data/scripts/numidium-v2/oblivion/ui/components/artwork.lua) clips the shared corner and edge textures at offsets 0 and 64. The [confirmation](../files/data/scripts/numidium-v2/oblivion/ui/components/confirmation.lua) uses a 700-unit paper width surrounded by a 44-unit border at 1280 × 960. It wraps the prompt, resizes the panel and captures input until closed. Exit Game requires confirmation. Cancel, Escape and gamepad B dismiss the dialog.

### Oblivion UI sounds

The [theme](../files/data/scripts/numidium-v2/oblivion/ui/theme.lua) uses `SoundService:PlaySoundFile(path)` to play non-spatial effects from `Oblivion - Sounds.bsa`. The VFS resolves replacement files at the same paths. Redirecting a SOUN record alone does not change these clicks.

| Theme entry | Original SOUN record | Sound file | Usage |
|---|---|---|---|
| `Theme.Sounds.Accept` | `UIMenuOK` | `sound/fx/ui/menu/ui_menu_ok.wav` | Default for buttons and general confirmations |
| `Theme.Sounds.Cancel` | `UIMenuCancel` | `sound/fx/ui/menu/ui_menu_cancel.wav` | Exit, Exit Game, Cancel and backing out |

Set `button.ClickSound = Theme.Sounds.Cancel` for a return button or set it to `nil` for a silent button. For a shortcut, activate the corresponding button with `button:FireActivated()` so its sound plays once. Where there is no button, use `Theme.PlaySound(Theme.Sounds.Cancel)`.

## Original investigation

Read-only investigation of the working tree based on `d47e478b62` on `main`, including local changes present during the audit. The phases below are proposals. No engine, game, configuration, or build changes were made for this investigation. Numidium was not launched. Recheck these findings as the client and server evolve.

**First milestone** — Boot an Oblivion-only profile to an interactive title without creating a TES3 player. Then prove that a local authoritative server can load the Imperial Prison, place a player and keep collision and movement synchronized. The scripted escape is a later milestone.

## Evidence and scope

- Inspected engine, shared components, Luau v2 scripts, API declarations and build configuration. The startup failures below are predictions from source inspection.
- Scanned the installed master’s record headers and compared them with reader declarations and the client store. Inspected BSA indexes, menu XML, fonts, NIF type tables and original INIs in memory. This does not establish that the client successfully loads every record or renders a scene.
- Decoded the nine original Bink movies and title MP3 using the existing RelWithDebInfo FFmpeg DLLs outside the UI. FFmpeg produced frames for all, including embedded movie audio. The MP3 produced nonfatal overread warnings. Check sound quality, frame pacing, synchronization, transitions and loop seams in the engine.
- No build, CTest run, gameplay trial, performance benchmark or physics backend comparison was executed. The target is the original PC Oblivion installation.

## Local data and profile

| Item | Location |
|---|---|
| Game root | `C:\Steam\steamapps\common\Oblivion` |
| Master | `Data\Oblivion.esm` under the game root |
| Stock settings | `Oblivion_default.ini` under the game root |
| User settings | `C:\Users\garet\Documents\My Games\Oblivion\Oblivion.ini` |
| Existing Morrowind configuration | `C:\Users\garet\Documents\My Games\Project Numidium\numidium.cfg` |

Use a separate profile to preserve the Morrowind setup. Start with just the base master, stock archives, movies and music. The installation contains DLC, Vortex deployments, loose replacements, OBSE, Oblivion Reloaded, alternative starts and substantial gameplay mods. Excluding plugin files alone can still leave loose asset overrides. Check the VFS resolution order in [registerarchives.cpp](../components/vfs/registerarchives.cpp).

The user INI lists these six original archives in order. All six indexes were present and used TES4 BSA version 103 (0x67). See [compressedbsafile.cpp](../components/bsa/compressedbsafile.cpp).

1. `Oblivion - Meshes.bsa`
2. `Oblivion - Textures - Compressed.bsa`
3. `Oblivion - Sounds.bsa`
4. `Oblivion - Voices1.bsa`
5. `Oblivion - Voices2.bsa`
6. `Oblivion - Misc.bsa`

The [content selector](../components/contentselector/model/contentmodel.cpp) reads TES4 metadata. The [launcher cell name loader](../apps/launcher/utils/cellnameloader.cpp) still filters for TES3. Verify discovery, archive order and cell selection separately.

## Startup, title and media

Both INIs agree on the startup movies, title intro, loop, music and credits. The user INI also names the separate New Game movie. Paths below are relative to Data. All nine movies are 1280 × 720 Bink video.

| Stage | Resource | Seconds | Embedded audio |
|---|---|---:|---|
| Startup 1 | `Video/bethesda softworks HD720p.bik` | 10.01 | Yes |
| Startup 2 | `Video/2k games.bik` | 6.01 | No |
| Startup 3 | `Video/game studios.bik` | 9.98 | Yes |
| Startup 4 | `Video/Oblivion Legal.bik` | 4.07 | No |
| Title intro | `Video/Oblivion iv logo.bik` | 13.95 | No |
| Repeating title map | `Video/Map loop.bik` | 25.03 | No |
| Title theme | `Music/Special/tes4title.mp3` | — | Separate music |
| New Game | `Video/OblivionIntro.bik` | 115.48 | Yes |
| Credits | `Video/CreditsMenu.bik` | 57.12 | No |
| Ending | `Video/OblivionOutro.bik` | 58.02 | Yes |

Relevant INI names are `SIntroSequence`, `SMainMenuMovieIntro`, `SMainMenuMovie`, `SMainMenuMusicTrack`, `SMainMenuMusic`, `SCreditsMenuMovie` and `SOblivionIntro`. Verify the precise music cue against the original game. Ignore the separate OR-prefixed media for the stock profile.

### Reconstructing the title in Luau v2

The supplied screenshot shows a parchment map, decorative top and bottom borders, a centered logo above the midpoint, a single dark brown text row near the bottom and a small lower-left version label. Use the installed assets. The original menu XML provides reference geometry and behavior. An XML runtime is unnecessary for this milestone.

| Archive | Resources |
|---|---|
| Misc | `menus/options/main_menu.xml`, `menus/prefabs/button_floating.xml` |
| Textures | `textures/menus/loading/loading_background.dds` |
| Textures | `textures/menus/loading/tes_oblivion_logo_final.dds`, `textures/menus/loading/tes_oblivion_logo_bink.dds` |
| Misc | `fonts/` bitmap definitions and companion atlases for Kingthings Regular, Kingthings Shadowed, Tahoma Bold Small, Daedric Font and Handwritten |

- The XML defines a hidden 1280 × 960 fallback backdrop. The final logo is 748 × 159, horizontally centered with a +3 offset at one quarter screen height +22.5. Its 760 × 169 Bink overlay starts at (−5, −5) relative to the final logo. Fade the overlay over three seconds. Keep logo and button visibility independently controllable.
- Center the horizontal row at reference Y 725. Preserve the order **Continue · New · Load · Options · Credits · Exit**. The version label is at (10, 935), font slot 3, zoom 75. Use Numidium's version information. Verify anchoring at 4:3, 16:9 and ultrawide separately from the movie scaling.
- The INI font slots are `Kingthings_Regular.fnt`, `Kingthings_Shadowed.fnt`, `Tahoma_Bold_Small.fnt`, `Daedric_Font.fnt` and `Handwritten.fnt`. Kingthings Regular has a 14,632-byte definition and 512 × 512 bitmap. Its structure appears compatible with [FontLoader](../components/fontloader/fontloader.cpp). Test registration, glyph metrics, encoding, scaling and fallback before assuming a new loader is needed.
- Continue should resume the latest compatible Numidium world and character. Explicitly design empty-save states, keyboard and controller focus, credits return and failed-load recovery. Reading original Oblivion save files would be a separate compatibility project.

## Startup blockers in execution order

1. [game.lua](../files/data/scripts/numidium-v2/game.lua) recognizes only `Morrowind.esm`. With Oblivion alone, [startup.v2.lua](../files/data/scripts/numidium-v2/startup.v2.lua) reports “No recognized content file loaded.” Other entry points return early. The client catches application script errors, so native loading may continue.
2. [Engine::prepareEngine](../apps/numidium/engine.cpp) starts the application scripts after the VFS and input exist. Loading UI can run concurrently with content loading. The early engine splash precedes game data. The interactive title waits for EngineReady, which follows world initialization, player creation and native UI initialization. [Bindings](../apps/numidium/mwluav2/bindings.cpp) also expose menu, save and network services at that late stage.
3. [Content preparation](../apps/numidium/mwluav2/contentpreparation.cpp) returns without TES3. [World::finishLoading](../apps/numidium/mwworld/worldimp.cpp) fills [TES3 globals](../apps/numidium/mwworld/globals.cpp). [DateTimeManager](../apps/numidium/mwworld/datetimemanager.cpp) requires gamehour, dayspassed, day, month, year and timescale. An unknown gamehour is a likely early native failure. [ESMStore::movePlayerRecord](../apps/numidium/mwworld/esmstore.cpp) needs a TES3 Player. World initialization also requires fSwimHeightScale and World::setupPlayer expects ESM::NPC. Oblivion supplies a different NPC record type.
4. [Single-player](../components/network/session.cpp) goes through [Content::loadWorld](../components/network/content.cpp) like a dedicated server. The [record catalog loader](../components/esmloader/recordloader.cpp) skips non-TES3 files. The [headless cell loader](../components/esmloader/interiordoor.cpp) explicitly rejects them. Both paths need an ESM4 provider.
5. [WorldSession](../components/network/worldsession.cpp) uses Esm3ExteriorCell identifiers and TES3 grid assumptions. [Network view](../apps/numidium/mwluav2/networkview.cpp) assumes an ESM::NPC player. [ContentService](../apps/numidium/mwluav2/classes/services/contentservice.cpp) resolves save locations through TES3 cells. Carry stable plugin-aware FormIDs, worldspaces and cell identities through player creation, streaming, replication, saves and display names.

**Design direction** — Make the title available once VFS, UI, input, sound, settings, content identification and save discovery are usable. Defer player, calendar and gameplay initialization to a world session. Audit frame callbacks that currently expect a world or player. Keep skip-menu startup working. Preserve the same server path for single-player and multiplayer.

## ESM4 and rendering inventory

The base master contained 1,167,016 records excluding its header and groups, across 63 distinct record signatures. Of those, 50 had matching low-level record declarations in the [ESM4 component](../components/esm4) listed by [CMake](../components/CMakeLists.txt). The [client store](../apps/numidium/mwworld/esmstore.hpp) registers 41 ESM4 types across supported formats, of which 31 occur in this master. These are type matches only. They say nothing about subrecord completeness or playability.

| Coverage | Group | Record signatures |
|---|---|---|
| Registered | World and placements | WRLD CELL LAND LTEX REFR ACHR ACRE |
| Registered | Architecture and environment | STAT DOOR FURN ACTI TREE FLOR LIGH SOUN |
| Registered | Actors | NPC_ CREA RACE HAIR EYES |
| Registered | Equipment and items | WEAP ARMO CLOT AMMO ALCH INGR BOOK MISC CONT |
| Registered | Leveled lists | LVLC LVLI |
| Reader declaration only | Settings and classes | GMST GLOB CLAS |
| Reader declaration only | Dialogue, quests, scripts | DIAL INFO QUST SCPT |
| Reader declaration only | AI, navigation, world | PACK PGRD IDLE REGN ROAD GRAS SBSP |
| Reader declaration only | Items and animation | APPA KEYM SGST SLGM ANIO |
| No matching declaration | Character, factions and AI | BSGN SKIL FACT CSTY |
| No matching declaration | Magic | EFSH ENCH LVSP MGEF SPEL |
| No matching declaration | Environment and loading | CLMT WATR WTHR LSCR |

- [EsmLoader](../apps/numidium/mwworld/esmloader.cpp) detects TES4 and resolves master indices. [ESMStore](../apps/numidium/mwworld/esmstore.cpp) dispatches only registered types. [WorldModel](../apps/numidium/mwworld/worldmodel.cpp) and [CellStore](../apps/numidium/mwworld/cellstore.cpp) handle ESM4 interiors, exterior worldspaces and placed references. Parent enable states use initial data. Live changes and persistence still need integration.
- [Terrain](../components/esmterrain/storage.cpp) has ESM4 landscape and texture paths. [Object paging](../apps/numidium/mwrender/objectpaging.cpp), [sound buffers](../apps/numidium/mwsound/soundbuffer.cpp), [class registration](../apps/numidium/mwclass/classes.cpp) and [ESM4 base objects](../apps/numidium/mwclass/esm4base.cpp) include rendering, sounds, static collision, tooltips, lights, doors and tree handling. Verify the visual output. A class registration alone provides no assurance of interactive behavior.
- [NIF support](../components/nif/niffile.hpp) includes Oblivion 10.0.1.2 and 20.0.0.5. [NPC appearance](../apps/numidium/mwclass/esm4npc.cpp) resolves race, sex, skeleton, clothing, armor and leveled equipment. [TES4 body assembly](../apps/numidium/mwrender/esm4npcanimation.cpp) has an open bone attachment issue. [NPC physics insertion](../apps/numidium/mwclass/esm4npc.hpp) is disabled.
- The older [Lua bindings](../apps/numidium/mwlua/types/types.cpp) include ESM4 types. The v2 scripts and services have no equivalent Oblivion game module. The [script reader](../components/esm4/loadscpt.cpp) skips compiled SCDA, and the [quest reader](../components/esm4/loadqust.cpp) skips important stage and objective data. Plan a TES4 compatibility layer inside the authoritative Luau architecture. MWScript work can inform the design.

### Scope of original progression

| Record | Count | Record | Count |
|---|---:|---|---:|
| Quests | 390 | Scripts | 2,393 |
| Dialogue topics | 3,817 | Responses | 19,278 |
| AI packages | 7,209 | Pathgrids | 8,228 |
| Spells | 1,137 | Enchantments | 1,542 |

## What has already moved into Luau v2

Start with the [first-party style guide](../files/data/scripts/numidium-v2/CODESTYLE.md), [script tree](../files/data/scripts/numidium-v2), [service declarations](../luau-spec/src/classes/services) and [client bindings](../apps/numidium/mwluav2/bindings.cpp).

| Area | Reusable today | Work specific to Oblivion |
|---|---|---|
| Startup | game.lua, loading/startup/controls/pause/world_ui entry points | Selector, startup lifecycle, content and starting cell |
| Shared scripts | signal.lua, activation.lua, movement.lua | Game rules, interaction policy, locomotion and camera |
| UI | ui/layout.lua, title_menu.lua, title_column.lua, multiplayer.lua, unthemed button, text and text_button | Theme, horizontal layout, artwork, sounds, cursors, dialogs |
| Widgets | Frame, ImageLabel, VideoFrame, TextLabel, Flex, Grid | Menu composition, transitions and responsive sizing |
| Services | UI, input, cursor, display, fonts, settings, VFS, content, localization, loading, sound, menu and RunService | Resource mapping, fonts, startup playlist, bindings |
| Sessions | NetworkService, SaveService, replication, SQLite worlds, characters and snapshots | Compatible save selection, identities, TES4 state and resumption |
| Gameplay | Physics queries, shared movement solver, animation and inventory infrastructure | Actor representations, animation selection, item data, equipment slots and interactions |
| Rules | Existing Morrowind implementations are examples | TES4 combat, progression, magic, character creation, AI, persuasion, crime, weather, dialogue, quests and scripting |

Many first-party rules are explicitly embedded from the Morrowind directory by [components/CMakeLists.txt](../components/CMakeLists.txt). Allow each authoritative server session to choose its own game rules. Keep game-specific formulas and assets out of shared services.

### Title reuse and remaining assumptions

[TitleMenu](../files/data/scripts/numidium-v2/ui/title_menu.lua) handles full-screen foreground video, skipping, looping backgrounds, artwork fallback, music replay, credits, dialogs, input capture, multiplayer hooks, world preparation, New Game intro, entering the session and returning to title. The [renderer](../apps/numidium/mwluav2/layoutengine/myguirenderer.cpp) already exposes playback states and restarts looped video.

Generalize the 300-pixel action width, vertical layout, right-hand version label, LoadRow visibility, single logo, single artwork layer and missing Continue action. Let each game supply its actions and dialogs. [LoadingService](../apps/numidium/mwluav2/classes/services/loadingservice.cpp) accepts one startup VideoFrame before the first loading frame. Keep playlist ordering in Luau. Test whether reusing the frame suffices or the startup wait must change. Check skip, missing assets, playback failure and returning from credits.

### Proposed organization

Keep shared utilities in `files/data/scripts/numidium-v2/`. Add reusable UI behavior under `ui/` when both games benefit. Keep per-game code beside `morrowind/`.

```text
numidium-v2/
  ui/
    title_menu.lua
    title_column.lua
    title_row.lua
    video_sequence.lua
    layout.lua
    multiplayer.lua
    components/
  morrowind/
  oblivion/
    startup.lua
    content_defaults.lua
    player_controls.lua
    camera.lua
    music.lua
    activation.lua
    locomotion.lua
    simulation.lua
    ui/
      theme.lua
      loading_screen.lua
      title_screen.lua
      title_actions.lua
      dialogs.lua
      pause_menu.lua
      components/
      settings/
      character_creation/
      inventory/
      hud/
```

Consider `Numidium.UI.Oblivion` following the Morrowind theme convention. Register new scripts in [files/data/CMakeLists.txt](../files/data/CMakeLists.txt). Keep new scripts on API v2 and mirror native API changes in [luau-spec/src](../luau-spec/src).

## Six development phases

### 1. Boot Oblivion independently

- Create an isolated profile, select Oblivion.esm, register the six archives and verify stock loose media.
- Add game selection and startup module hooks. Separate application readiness from gameplay initialization. Make menu, audio, settings and safe save discovery available without TES3 globals, player, GMSTs or a server session.
- **Exit check** — Reach an interactive title shell with only Oblivion content. Verify Morrowind title, normal start and skip-menu startup still work.

### 2. Build the Oblivion title screen in Luau

- Play the four startup clips with skip handling, logo intro, animated map, theme, original logo fade, fonts, button row and version. Check the screenshot at 4:3 and widescreen.
- Implement mouse, keyboard and gamepad navigation, Options, Credits and Exit. Give New, Load and Continue truthful availability states until their session paths work.
- **Exit check** — Let the map loop twice, skip each clip, return from Credits and Options, handle missing media gracefully and exit cleanly.

### 3. Load the Imperial Prison through the authoritative server

- Implement ESM4 catalogs, stable reference identities, cell loading, placements, collision and door destinations. Support an agreed test spawn, a game-independent player representation, movement, camera and synchronized transforms.
- Connect New to session preparation, play the New Game cinematic and enter the world. Defer full creation and tutorial scripting.
- **Exit check** — Walk the room, climb stairs, hit walls, test a doorway and return to title. Check local prediction against server movement. Repeat on a dedicated server.

| Verified record | Base-master FormID | Editor ID |
|---|---|---|
| Player NPC base | `00000007` | Player |
| Imperial Prison | `0001FBB9` | ImperialDungeon01 |
| Exterior world | `0000003C` | Tamriel |

The cell group contains 453 REFR, 9 ACHR, 5 ACRE and one PGRD. The REFR count includes 387 statics, 19 lights and 11 doors. All 172 distinct static model paths were present in the original Meshes archive. No loose replacements were found for those particular paths. These are raw placements, including markers and potentially disabled objects. The exact player spawn still needs verification.

### 4. Establish a playable world

Add door activation and teleportation, cell transitions, Tamriel streaming, terrain collision, water, lighting, clock, weather, NPC presentation, basic interactions, inventory and equipment. Add dynamic props incrementally. Persist world and character state in SQLite.

**Exit check** — Travel across interior and exterior boundaries, manipulate an object, save, leave, resume and verify position, inventory, doors and settled props. Verify Continue selects a compatible save.

### 5. Implement Oblivion gameplay

Implement character creation, attributes, skills, combat, magic, enchantments, alchemy, crime, ownership, factions, persuasion, lockpicking, AI packages, dialogue, voice, journal, maps, fast travel, HUD and menus. Use the server for authoritative outcomes and Luau for game rules. Start with the subset needed by the tutorial.

**Exit check** — A character can participate in representative combat, equipment, dialogue, crime and progression scenarios with consistent results after reconnecting.

### 6. Restore original progression

Complete quest stages, conditions, events, script execution or compatible translation, AI schedules, dialogue and scripted scenes. Validate the original prison escape before broadening to the rest of the base game. Treat DLC, OBSE and mod compatibility as separate follow-up scopes.

**Exit check** — Complete the escape from a fresh character, resume from checkpoints and continue into Tamriel with the expected state. Expand regression coverage quest by quest.

## Physics decision — keep Bullet initially, evaluate Jolt for dynamics

This is a recommendation pending a benchmark. Preserve Morrowind movement as a compatibility target regardless of backend. The title work is independent of this decision.

### What Numidium does now

- [System Bullet selection](../CMakeLists.txt) and the [bundled recipe](../extern/CMakeLists.txt) select BulletCollision and LinearMath. The local project likewise links these two. [Physics::Scene](../components/physics/scene.cpp) uses btCollisionWorld. Full rigid-body dynamics would require explicit integration even if Bullet stays.
- [CharacterSettings and CharacterWorld](../components/physics/character.hpp), [SweepWorld](../components/physics/characterworld.hpp) and the [shared movement solver](../components/physics/character.cpp) separate much of the character behavior from scene queries. [Luau v2 movement](../components/luav2/movement.cpp) supplies movement policy. Preserve hull dimensions, step up/down, slope limits, grounding, gravity, collision margins, water behavior and filtering.
- [Query, Hit and Cast](../components/physics/query.hpp) are a useful starting point. Coupling remains in [Body and Scene](../components/physics/scene.hpp), CharacterHit's btCollisionObject pointer, BulletShape resources, [server collision loading](../components/esmloader/interiorcollision.cpp), [client physics](../apps/numidium/mwphysics), [navigation](../components/detournavigator) and interaction meshes. Replacing every use before the first playable cell would widen the regression surface.
- [NIF physics readers](../components/nif/physics.cpp) parse body properties, shapes and constraints. The [Bullet NIF loader](../components/nifbullet/bulletnifloader.cpp) currently approximates Gamebryo collision with visible geometry. Every candidate needs an importer that respects the authored Havok data.

### Which shapes to prioritize

Read-only inspection of block type tables in the 172 distinct stock Imperial Prison static NIFs gave these counts. Rows overlap. A block type's presence does not establish dynamic behavior or a valid shape hierarchy.

| NIF block type | Files |
|---|---:|
| bhkCollisionObject | 144 |
| bhkRigidBody | 134 |
| bhkRigidBodyT | 10 |
| bhkMoppBvTreeShape | 108 |
| bhkNiTriStripsShape | 108 |
| bhkConvexVerticesShape | 23 |
| bhkBoxShape | 11 |
| bhkCapsuleShape | 3 |
| bhkRagdollConstraint | 2 |
| No bhk or hk types | 28 |

Follow the authored collision object, body and shape references. Start with triangle strips under tree wrappers and rebuild the acceleration structure for the chosen backend. Validate unit scale, body and local transforms, triangle winding, margins, collision layers and filters. Handle convex hulls, boxes and capsules next. Check markers and deliberately non-solid assets before enabling any visual-mesh fallback. Later add mass, inertia, friction, restitution, damping, motion types, hinges, ragdolls and other constraints. Sample actual props and actors separately from this static subset.

### Candidate comparison

| Backend | Reason to use it | What to prove |
|---|---|---|
| [Bullet Dynamics](https://github.com/bulletphysics/bullet3/blob/master/src/BulletDynamics/Dynamics/btDiscreteDynamicsWorld.h) | Existing collision shapes, queries and deployment. Can add dynamic bodies, constraints and simulation stepping. | Integrate dynamics and compare stability, contact behavior, streaming and CPU cost. Lowest migration risk. |
| [Jolt](https://github.com/jrouwe/JoltPhysics#readme) | Background batch preparation, concurrent queries, cylinders, rigid bodies, ragdolls and optional double-precision positions fit streamed CPU worlds. First alternative to prototype. | Match sweeps, contact normals, filters, precision and gameplay tolerances. Validate scene lifetime and concurrency in the server. |
| [PhysX](https://nvidia-omniverse.github.io/PhysX/physx/5.4.1/docs/SceneQueries.html) | CPU queries, rigid bodies and [joints](https://nvidia-omniverse.github.io/PhysX/physx/5.4.1/docs/Joints.html). [GPU acceleration is optional](https://nvidia-omniverse.github.io/PhysX/physx/5.4.1/docs/GPURigidBodies.html). | Demonstrate a concrete CPU advantage or feature requirement. Verify controller hull behavior, cooking, deployment and platform support. |

### Suggested experiment and decision gates

1. Record baseline Morrowind movement and interactions in the current engine. Extend [server physics tests](../apps/numidium_server/testphysics.cpp) and check the same inputs against client prediction. Include stairs, slopes, wall sliding, falling, swimming, actor blocking, door reversals, camera clipping, interaction rays and dropped items. Keep Morrowind clutter static where its rules require it.
2. Introduce a small backend-neutral description of collision geometry, transforms, materials, filters and body identity. Feed Bullet first. Keep Luau services and game rules independent of native body pointers. Use stable identities for networking and saves.
3. Test the same prison room and a controlled set of loose props, stacks, swinging chains, a trap, a door and a ragdoll in Bullet Dynamics and Jolt. Compare one backend at a time. Avoid two competing authoritative simulations in a cell.
4. Let the server step gameplay bodies at a fixed tick. Predict character movement against synchronized collision, interpolate remote bodies and reconcile corrections. Replicate relevant poses, velocities and sleep state. Test late joins, cell eviction, crossings and save/reload. Avoid assuming bit-identical simulation across machines.
5. Compare server median, p95 and p99 tick time, cell insertion spikes, memory, active and sleeping body counts, stack drift, tunneling, movement differences, prediction corrections and bandwidth. Use the same scenes, timestep, hardware and comparable solver quality. Decide on a migration only if measurable gains justify the compatibility work.

### Returning to the work

Start with **Phase 1**. Keep the current Morrowind profile and baseline tests intact. Use the repository presets for shared builds, put disposable test artifacts under `ai-tests/`, and keep persistent tests in their normal suites. A future backend change can proceed independently once the collision importer and representative measurements exist.
