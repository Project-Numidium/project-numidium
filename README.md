<p align="center"><img alt="Project Numidium logo" src="https://gitlab.com/project-numidium/project-numidium/-/raw/main/files/logo/project-numidium-icon-s.webp?ref_type=heads"></p>

Project Numidium
======

Project Numidium is an open-source RPG engine based on OpenMW. Playing Morrowind, Oblivion, etc. all require a copy of the original game data.

This fork of OpenMW focuses on using AI-assisted programming and code to expand the Lua API and engine capabilities without purely vibecoding it into existence. An AGENTS.md file has been added to keep LLMs sane. An `ai-notes` directory is the home for AI jargon and general hand-offs and context compaction reallocation for when your LLM agent needs to re-learn or learn from a new chat for this repository.

**Vibecoding is not allowed.**

The goal is: Less talking, more doing. Quicker release cycles.

Philosophy behind the code of this repository is that it is API-focused and not syntax-focused. It:
- Is not meant to be human-reviewed
- Is meant to be AI-reviewed and AI-assisted
- Is not to be vibecoded
- Is meant to be tested by a human and AI-assisted

Usage of GPT Dot (or similar in other harnesses if available) is encouraged only when a thorough and detailed plan is available, otherwise use individual conversation workflows for your LLM agent/harness.

* Version: 1.0.0
* Discord: [Project Numiodium Discord](https://discord.gg/qCm29MdqUr)
* License: GPLv3 (see [LICENSE](https://gitlab.com/house-aeternus/project-numidium/-/raw/main/LICENSE) for more information)

Font Licenses:
* DejaVuLGCSansMono.ttf: custom (see [files/data/fonts/DejaVuFontLicense.txt](https://gitlab.com/house-aeternus/project-numidium/-/raw/main/files/data/fonts/DejaVuFontLicense.txt) for more information)
* DemonicLetters.ttf: SIL Open Font License (see [files/data/fonts/DemonicLettersFontLicense.txt](https://gitlab.com/house-aeternus/project-numidium/-/raw/main/files/data/fonts/DemonicLettersFontLicense.txt) for more information)
* MysticCards.ttf: SIL Open Font License (see [files/data/fonts/MysticCardsFontLicense.txt](https://gitlab.com/house-aeternus/project-numidium/-/raw/main/files/data/fonts/MysticCardsFontLicense.txt) for more information)

Documentation and Luau Declaration Parsing for Docs
---------------------------------------------------

The documentation website is an Angular project that can be staticly compiled. It is found in the `docs-v2` directory with its own `docs-v2/README.md`.

Luau declarations are parsed into JSON by the `apps/luau-spec-export`. This process is automated by the `luau-spec` project as a Node build step. Read the `luau-spec/README.md` for more information on managing Luau declarations and outputting the JSON for use in the docs.

Architectural Changes from OpenMW
---------------------------------

There are many to list, but here are some of the major ones:
- Moved to SDL3 from SDL2
- Migrated to Jolt from Bullet
- LuaJIT and Sol to Luau
  - Migration from OpenMW's script contexts in favor of Server/Client contexts only
- Project Numidium engine refactored to be Server/Client-aware engine architecture
  - This means single player is also a server/client just with 0 latency
- MWScript compiler separated from the engine
- Deprecation of the legacy OpenMW Lua API
  - Luau v2 API in place and OOP focused with improved synchronization locations and entry points for same-frame UI/input updates
  - Game code refactored to be namespaces to specific games (when needed, for mechanics or UI components) or game agnostic
- Multiplayer natively supported for all games (Morrowind, Oblivion, Fallout, etc.) via Steam's GameNetworkSockets
- (TODO) Delete OpenGL forever. Move to Vulkan only

Current Status
--------------

TBA once new engine rewrite is stable and fully playable.

Platform Support
------------------

The officially supported platforms at this time are:

- Windows 10 or later
- macOS 14.8 or later
- Linux

We do not support 32-bit platforms.

Contributing
---------

Not sure what to do with all your free time? Project Numidium is always looking for new contributions. [See here for how to contribute.](./CONTRIBUTING.md)

The data path
-------------

The data path tells Project Numidium where to find your Morrowind files. If you run the launcher, Project Numidium should be able to pick up the location of these files on its own, if both Morrowind and Project Numidium are installed properly (installing Morrowind under WINE is considered a proper install).

Command line options
--------------------

    Syntax: numidium <options>
    Allowed options:
      --config arg                          additional config directories
      --replace arg                         settings where the values from the
                                            current source should replace those
                                            from lower-priority sources instead of
                                            being appended
      --user-data arg                       set user data directory (used for
                                            saves, screenshots, etc)
      --resources arg (=resources)          set resources directory
      --help                                print help message
      --version                             print version information and quit
      --data arg (=data)                    set data directories (later directories
                                            have higher priority)
      --data-local arg                      set local data directory (highest
                                            priority)
      --fallback-archive arg (=fallback-archive)
                                            set fallback BSA archives (later
                                            archives have higher priority)
      --start arg                           set initial cell
      --content arg                         content file(s): esm/esp, or
                                            ngame/naddon/nscripts
      --groundcover arg                     groundcover content file(s): esm/esp,
                                            or ngame/naddon
      --no-sound [=arg(=1)] (=0)            disable all sounds
      --script-all [=arg(=1)] (=0)          compile all scripts (excluding dialogue
                                            scripts) at startup
      --script-all-dialogue [=arg(=1)] (=0) compile all dialogue scripts at startup
      --script-console [=arg(=1)] (=0)      enable console-only script
                                            functionality
      --script-run arg                      select a file containing a list of
                                            console commands that is executed on
                                            startup
      --script-warn [=arg(=1)] (=1)         handling of warnings when compiling
                                            scripts
                                            0 - ignore warnings
                                            1 - show warnings but consider script as
                                            correctly compiled anyway
                                            2 - treat warnings as errors
                                            (specify an absolute filename or a
                                            filename relative to the current
                                            working directory)
      --skip-menu [=arg(=1)] (=0)           skip main menu on game startup
      --new-game [=arg(=1)] (=0)            run new game sequence (ignored if
                                            skip-menu=0)
      --encoding arg (=win1252)             Character encoding used in Project Numidium game
                                            messages:

                                            win1250 - Central and Eastern European
                                            such as Polish, Czech, Slovak,
                                            Hungarian, Slovene, Bosnian, Croatian,
                                            Serbian (Latin script), Romanian and
                                            Albanian languages

                                            win1251 - Cyrillic alphabet such as
                                            Russian, Bulgarian, Serbian Cyrillic
                                            and other languages

                                            win1252 - Western European (Latin)
                                            alphabet, used by default
      --fallback arg                        fallback values
      --no-grab [=arg(=1)] (=0)             Don't grab mouse cursor
      --export-fonts [=arg(=1)] (=0)        Export Morrowind .fnt fonts to PNG
                                            image and XML file in current directory
      --activate-dist arg (=-1)             activation distance override
      --random-seed arg (=<impl defined>)   seed value for random number generator
