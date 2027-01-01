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

## Actor life and MS91

The placement flag Rec_StartDead applies to actors. The disabled flag, zero
base health on auto-calculated NPCs and death are independent. An unresolved
reference or a non-actor has no Dead value. GetDead uses the same server
snapshot path in CTDA and SCDA. Live and suspended actors retain their normal
attributes. A change before first load goes into pendingActorLife in the
simulation save and transfers to the actor before it enters the replicated graph.

GetDeadCount tracks death transitions by base record. An authored corpse,
reloading a corpse and repeated Kill calls do not add deaths. Resurrection
restores life without reducing the historical count. Oblivion decides essential
knockdown, recovery and death event dispatch in Luau. A scripted distant death
is delivered on the next eligible load if the actor is still dead. Resurrection
currently leaves inventory and script locals intact.

MS91 checks Mogens (0x85955), J'Baasha (0x85957), Ayisha (0x85958) and
Mensa Selas (0x85959). These references begin disabled in Tamriel. The
installed-data test changes their life state while the player remains in prison
and checks the original quest script after SQLite restore.

## Remaining command groups

| Group | Finding and next step |
| --- | --- |
| GetDisabled, GetDistance, GetInSameCell, GetInCell, GetInCellParam, GetIsID, IsInInterior, GetInWorldspace | Already read snapshots. Keep these independent of active simulation handles. |
| Lock, Unlock, GetLocked | Candidates for persistent lock state. Preserve the level and key information alongside the locked flag. |
| SetOpenState, GetOpenState | Persist a settled state for unloaded doors. Live transitions also drive collision and animation. |
| GetDead, Kill, Resurrect, GetDeadCount | Use placement life state and world death history. The game owns death events and count updates. |
| GetActorValue, SetActorValue, ForceActorValue | Health is available through actor snapshots. Other distant reads can use available record fields. Runtime modifiers and distant writes need a separate actor-value system. |
| Race, sex, class, creature, faction membership and rank comparisons | Use the active actor first and fall back to the resolved NPC or creature record. Dormant runtime changes to those fields are not included in the life snapshot. |
| MoveTo | The destination can use a snapshot once cross-cell relocation handles coordinate spaces and ownership. The current move is cell-local. |
| SetGhost, SetUnconscious, SetIgnoreFriendlyHits | Already store game-specific flags through persistence pages. |
| GetItemCount and inventory commands | Authored contents cannot represent later transactions. Keep count and ownership changes in the inventory system. |
| PlayGroup, PickIdle, combat, Look, conversation, EvaluatePackage, linked path points | These use active animation, AI, dialogue or navigation state. Keep live handling until deferred behavior is defined. |

Existing saves without the placement overrides entry use their existing object
state and authored defaults. A quest that already stopped before the fix will
not automatically replay its missed commands.
