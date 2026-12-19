# 7J Multiplayer menu

## Implementation

- The title screen opens the shared controller in `ui/multiplayer.lua`. Morrowind views live in `morrowind/ui/multiplayer/`. The in-game menu forwards session requests to `pause_multiplayer.v2.lua`.
- Hosting starts an embedded server. Local-only is the default. A remote listener issues a new invite at startup. Protocol 17 carries the world name with the character list. Update dedicated servers and clients together.
- Host a Copy works with private worlds from the shared simulation. It preserves the source and creates a new world ID. No legacy `.omwsave` import.
- Run `scripts/test_inventory_ui.py` with `--network`, `--numidium` and `--data` to exercise the title menu in an isolated profile. The server tests cover world copies, private rosters and content checks.

## Approved designs

The three sheets show proposed views. Use the live title artwork, fonts, menu opacity, window borders, focus colors and button sounds when implementing them. The parchment is a stand-in for the background.

## Entering a world

![Join, host, progress and character selection](01-entry.png)

**Multiplayer** opens a centered TitledWindow over the title artwork. Hide the title actions, keep music playing and focus the Address field. Start on Join Game. Switching tabs keeps both drafts while the window is open. Back closes it and restores focus to Multiplayer. Hide the entry when the build lacks NetworkService.

| View | Action | Result |
| --- | --- | --- |
| Join Game | Enter address, port and invite | Accept numeric IPv4, IPv6 or localhost. Default to UDP 25565. Require a port from 1 to 65535. An external listener needs its current 96-character code even on the host machine. A loopback-only listener accepts a blank code. |
| Join Game | Show / Hide | Reveal the pasted code in a horizontally scrolling field. Mask it again on blur. Never log or save it. |
| Join Game | View Files | Open a scrollable, numbered list of local files in load order. Back restores the form. Changes happen in the launcher. |
| Join Game | Join | Show field errors beside the input. If valid, call Join with manual selection enabled and open Joining Game. |
| Host Game | Select New World | Show an editable name, the game's starting area and the current content. No manual cell list. Always offer this row, including on an empty profile. |
| Host Game | Select a hosted world | Show the saved name, last played time, starting area and content summary. Resume that world by ID with its recorded starting cell. Each character resumes at its own saved position. |
| Host Game | Select a single-player world | Mark it as single-player. Change Host to Host a Copy. Show a confirmation with an editable copy name. Only offer compatible private worlds created by the shared simulation. |
| Host Game | Listen on | Offer This computer only by default, usable local interface addresses, and an advanced manual address or all interfaces. Explain which choices allow remote players. Show a usable LAN address for sharing, never a wildcard. |
| Host Game | Host | Validate name, world availability, content, bind address and port. Start the embedded server with manual character selection. Show Starting Game. A guest never needs to start a server. |
| Joining or Starting Game | Cancel | Request Disconnect once, wait for cleanup and restore the initiating tab. Ignore late success from a cancelled attempt. Stop an embedded host on cancellation. |
| Joining or Starting Game | CharactersReady | Replace progress with Choose Character. Use the server's private roster and the world name if available. |
| Choose Character | Select a row, then Play | Highlight the last played entry by default. Submit its ID and disable repeat submissions. Double-click or controller confirm on a selected row does the same. |
| Choose Character | New Character | Open the name dialog. Open it automatically for an empty roster. Cancel returns to the picker, where Play stays disabled until a row is selected. |
| Choose Character | Disconnect | Return to the initiating tab. For an embedded host call this Stop Hosting and confirm it ends the session. |

## Creation and session management

![New world, new character, session details and a failed connection](02-session.png)

- **New Character.** Create and Play submits a name unique to this account in this world. Check the existing 64 UTF-8 byte limit and invalid whitespace or controls. Disable creation at 16 characters and explain why. Keep the draft on rejection. Character appearance, class and birthsign belong to the later character creation work.
- **Selection timeout.** The server allows two minutes from roster delivery. Show a warning during the last 30 seconds, including inside the name dialog. A rejected choice does not restart the timer. Expiry returns to the correct form with an explanation.
- **Entering the world.** Wait for Connected before calling EnterWorld once. Use the existing loading screen while gameplay attaches. Guests go straight into play. For a remote host, show Multiplayer Session once on entry so the invitation is immediately available. No ready checks or waiting for other players. An already running world continues simulating while a menu is open.
- **Multiplayer Session.** Reopen from the in-game menu. Show world name, endpoint and a live player list. Mark the local player. Show a host indicator only when the server identifies one. A dedicated server may have no host player.
- **Host actions.** Show or hide the invite. Copy copies the entire code without revealing it and shows brief confirmation. A selectable, horizontally scrollable value is the fallback if copying fails. For a local-only session hide invite controls and explain that remote players cannot connect. Return to Game closes the window.
- **Guest actions.** Show Leave Game and Return to Game. Omit the host's invite and shutdown tools. Leave Game asks for confirmation, disconnects the local player and returns to the title. Other players continue.

## Confirmations and recovery

![Host a copy, content list, end session and lost connection](03-dialogs.png)

| Situation | Response |
| --- | --- |
| Host a Copy | Create and Host makes a separate multiplayer world with a new ID, preserving the original and the host's character. Cancel makes no changes. Resume the copy directly on later visits. No legacy .omwsave import. |
| Incompatible or unavailable world | Keep the row visible and explain why hosting is unavailable. Offer View Files on a content mismatch. Report a locked or unreadable world separately. |
| Invalid or expired invite | Return to Join Game, clear the invalid code and focus the invite field. A restarted host must share a new code. |
| Content mismatch | Show View Files and Back to Join. Only label specific files as mismatched if the server provides that information. The current handshake compares a combined fingerprint. |
| Port busy, address unavailable, server full, account in use, version mismatch or timeout | Show a short reason and a relevant action. Preserve editable fields. Retry only transient failures. Never put errors in the title version label. |
| Connection lost | Tear down the old view before offering Reconnect or Back to Join. Retain the invite only in memory for an immediate retry. Reauthenticate and reselect the previous character only if its ID is still in the returned roster. Otherwise reopen the picker. |
| Host stopped deliberately | Explain that the session ended. Return to Join Game. Clear the stale invite. |
| End Session or host quit | Cancel keeps everyone connected. Save and End requests a checkpoint, waits for success, then closes the listener and disconnects guests. Show a save failure with Retry and Cancel. Never claim a successful save before acknowledgement. |

## Implementation boundaries

1. **Shared CLIENT flow.** One Luau controller for NetworkService events, pending actions, cancellation, reconnect and disposal. Keep game-specific labels, starting area, order and views under the Morrowind UI. Reuse TitledWindow, MessageModal, ScrollPanel, Dropdown and ListItem. Use Flex and Grid with measured text. Keep action buttons reachable when the window shrinks.
2. **Required engine support.** Add a world catalogue for hosted and private saves, display metadata and a safe copy operation. Expose usable bind addresses and the selected endpoint, ordered local content names, safe masked text entry and user-initiated copying. Supply the world display name at roster time, session player information for the menu, structured failure reasons and checkpoint completion. Update the Luau declarations with each binding. Use indeterminate progress unless the engine reports real stages.
3. **Interaction.** Tab and controller navigation follow reading order. Enter submits the focused form. Escape or controller Back dismisses the topmost dialog first. Restore focus to the invoking control. Default destructive confirmations to Cancel. Localize strings, support keyboard paste and keep long names and codes inside their fields.
4. **Verification.** Run the existing RelWithDebInfo suites. Exercise a first-time host, returning host, dedicated server guest, separate guest profiles, empty and full rosters, manual character rejection, stale invite, incompatible files, cancellation and reconnect. Check that a copied private world remains unchanged, a failed save leaves the host active, and a guest leaving never ends the session. Verify keyboard, mouse and controller focus at small viewport sizes and higher UI scale.

Server browsing, matchmaking, relay hosting, chat, administration and character transfers are separate features.
