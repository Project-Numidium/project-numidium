# Project Numidium console

In a private single-player world, press the Console binding (grave / tilde by default) during gameplay. The window pauses gameplay. Enter submits, Tab completes the last word, Up and Down recall history, Page Up and Page Down scroll, and Escape or the bound key closes it.

Click outside the window to select a visible reference. Its name and instance ID appear in the title. Click it again or click empty space to clear it. Unqualified commands target the selection or, without a selection, the player. Use `player->` to force the player and `selected->` to require a selection. Closing clears the selection.

Changes are real gameplay edits and can persist in saves. Use a test snapshot. Commands ignore case. Quote IDs and cell names containing spaces or commas.

Scenery such as walls, furniture and fixed lights can be selected. `ObjectInfo` (also `Inspect` or `ori`) reports the instance, transform, placement content file, mesh, textures, sources, NPC parts and script when available. A runtime placement may have no source plugin. The content file identifies the placement and can differ from the archive or directory supplying its assets.

`Disable` hides only the selected instance and removes its collision. The hidden object stays selected so you can use `Enable` immediately. If you close the console or switch targets, return to the same area and use `Enable 989` with the actual ID from the console title in place of 989. `GetDisabled` reports 1 for disabled and 0 for enabled.

## Examples

| Goal | Command |
| --- | --- |
| Browse commands | `help`, `help Set`, `help AddItem` |
| Identify a selected NPC | `selected->Inspect`, `Stats`, `Inventory` |
| Compare base and effective disposition | `GetDisposition`, `GetDerivedDisposition` |
| Change NPC behavior | `selected->SetFight 10`, `selected->SetHello 80` |
| Change player stats | `player->SetStrength 120`, `player->ModEnchant 5`, `player->SetLevel 25` |
| Test natural skill advancement | `player->AddSkillExperience Block 0.5` |
| Change health | `player->SetHealth 500`, `player->SetMaxHealth 100` |
| Find IDs | `Search weapon dagger`, `Search creature saint`, `Search spell fire` |
| Give gold and a filled gem | `player->AddItem gold_001 10000`, `player->AddSoulGem "golden saint" misc_soulgem_grand` |
| Test repairs | `player->AddItem "iron dagger" 1`, `player->SetCondition "iron dagger" 200` |
| Find and edit a particular stack | `player->Inventory dagger`, then use the stack ID without brackets in place of the record ID |
| Test equipment | `player->Equip "iron dagger"`, `player->Unequip "iron dagger"` |
| Test spells | `player->AddSpell "fire bite"`, `Effects`, `Dispel`, `player->RemoveSpell "fire bite"` |
| Change the clock | `Set GameHour To 12`, `Set Timescale To 30` |
| Travel or inspect coordinates | `COC "Balmora"`, `COE -2 -9`, `GetPos`, `GetRot Z` |
| Spawn a nearby creature | `PlaceAtPC "skeleton" 1 128 0` |

Direct base edits can exceed normal progression limits. Setting a current vital above its maximum raises the maximum too. GameHour moves forward to the requested hour, crossing midnight when necessary. COC uses a named cell's entry search. PositionCell accepts the cell name first, followed by X, Y, Z and optional yaw in degrees. PlaceAtPC supports NPCs, creatures and containers.

## Startup and extension

Use `--skip-menu --script-run <file>` for a private startup command file. Use one command per line, up to 512 UTF-8 bytes per command. Blank lines and lines starting with a semicolon or hash are ignored. Results appear in the log. Manual history is stored in `history-Morrowind.Console.txt` under user data. The General setting `console history buffer size` controls persistence up to 4096 lines. Zero keeps history in memory only.

SERVER scripts may register commands during initialization. Each command receives the authenticated player, their actor and the resolved target. Use the normal gameplay APIs for edits so the existing replication scopes and persistence rules apply.

```lua
Numidium.Services.CommandService:RegisterCommand({
    Name = 'Who',
    Description = 'Print the selected actor name',
    Target = 'Actor',
    Execute = function(context)
        return context.Target.Name
    end,
})
```

Hosted and joined sessions have no command endpoint. A future admin feature needs server-side permission checks per sender and command before dispatch. The console accepts registered commands only. Lua contexts, arbitrary evaluation and the legacy MWScript console are retired.
