# TES4 reference access audit

The server owns the world-wide enabled state of authored placements. The Luau
`ReferenceService:SetEnabled(id, enabled, viewer)` operation accepts decimal
placement IDs. Passing a player actor checks access for that viewer. The change
is shared across the world. The player reference itself remains player-relative.

## Startup and distant quests

- Startup (0x255de) enables ChorrolMasterMapMarker (0x20096). The base master
  already enables the marker. Check for an explicit write to prove the command ran.
- MS06Script (0x347c7) enables ForlornWatchmanRef (0x35cad), an initially
  disabled actor. Test both the effective value and persistence after restore.
- Neither operation should create a cell, spawn an actor, or emit an OnLoad event.
  Tests in apps/components_tests/esmloader/testinteriors.cpp cover these cases
  through the absence of active targets and the persisted overrides.
- TES4 enable children inherit the root's effective value with the accumulated
  inversion. This implementation rejects direct writes to linked children.
  The loader checks for missing parents and cycles.

## Remaining command groups

| Group | Finding and next step |
| --- | --- |
| GetDisabled, GetDistance, GetInSameCell, GetInCell, GetInCellParam, GetIsID, IsInInterior, GetInWorldspace | Already read snapshots. Keep these independent of active simulation handles. |
| Lock, Unlock, GetLocked | Candidates for persistent lock state. Preserve the level and key information alongside the locked flag. |
| SetOpenState, GetOpenState | Persist a settled state for unloaded doors. Live transitions also drive collision and animation. |
| GetDead, Kill, SetActorValue, ForceActorValue | Need saved actor state and event semantics. A missing actor cannot safely be treated as alive. |
| GetIsRace, GetIsSex and comparisons | Check the current actor first. An authored record fallback needs to account for runtime changes. |
| MoveTo | The destination can use a snapshot once cross-cell relocation handles coordinate spaces and ownership. The current move is cell-local. |
| SetGhost, SetUnconscious, SetIgnoreFriendlyHits | Already store game-specific flags through persistence pages. |
| GetItemCount and inventory commands | Authored contents cannot represent later transactions. Keep count and ownership changes in the inventory system. |
| PlayGroup, PickIdle, combat, Look, conversation, EvaluatePackage, linked path points | These use active animation, AI, dialogue or navigation state. Keep live handling until deferred behavior is defined. |

Existing saves without the placement overrides entry use their existing object
state and authored defaults. A quest that already stopped before the fix will
not automatically replay its missed commands.
