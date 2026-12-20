# Phase 7 contact decision

Bullet is still the control and default. No policy change is included. A decision is needed before changing how characters leave a touching surface, how equal supports are identified, or how a sweep starting inside a surface picks its target.

## What changes in play

| Case | Smallest reproduction | Measured impact |
|---|---|---|
| Leaving the floor | Balmora, Guild of Mages, rug placement 56841 alone (meshes/f/furn_rug_02.nif). Cylinder radius 16, height 120, centered at (-467, -298.409882, -189.709869). Sweep to Y -302.25528 or raise Z by 0.4, 2 or 34. | Bullet misses all four. Jolt blocks all four at fraction zero with normal about (0, -0.000000163, 1). Both agree on the downward contact and the approach from ten units above. In four dedicated runs (one instrumented), the Jolt pair starts walking and never reaches the expected backward run. The Bullet control and both mixed pairs reached it. |
| Grazing a stair | Same cylinder from (0, 40, 61) to (0, 40, 95). Riser center (0, 80, 8), half extents (80, 24, 8). | Bullet blocks at fraction zero with normal Z around -4.44e-14. Jolt clears the riser. Four of twelve tangent probes differ. At tick 24, feet Y/Z are 39.8/1 vs 41.67/17. Error exceeds 0.1 on 96/120 ticks, peaks at 16.11 and ends at 1.87. |
| Support identity | Two touching flat boxes meet at Y 62. Sweep the same cylinder from Z 61 to -3 at Y 53.3333435. | Both reach the floor at approximately 1/64. Bullet selects body 1, Jolt body 2. Support differs on ticks 32, 33 and 39 of 120 with zero position error. A script checking what the actor stands on could observe this. |
| Radius-8 target | Census Office origin 481437, targets 481431/481434. In Seyda Neen use 113846 and 113980 as probe origins. | One of 80 indoor probes changes target at nearly equal distance. Two of 233 exterior probes hit at zero instead of about 121.50 and 42.66 units along the cast. The affected IDs change from 113846 to 113825 and 113973 to 113828. |

These counts describe selected tests. Live gameplay incidence is unknown. Across the original fixtures 22/24 movement cases pass, all 12 interaction targets match, all 313 placement rays match, and no installed radius-8 hit/miss changes. The extra Guild route is outside that sample. Target changes in physical sweeps do not establish that players activate a different object. The experimental runtime keeps visual activation on Bullet.

## Decision requested

1. Should a touching character be allowed to move away from support, and how should near-parallel motion be classified? A strictly separating test would free the three upward probes. The backward sweep projects only about +0.00000063 onto the reported normal. A cutoff could reverse it. Treating every tangent as blocked changed stair slope and support. Rejecting every parallel initial sphere contact changed the exterior result to seven target and eleven distance failures.
2. When simultaneous contacts are indistinguishable geometrically, must the precise old placement ID win? A fixed lowest-ID or insertion-order rule disagrees on neighboring seam samples. A deterministic preference for prior support could improve stability while changing observed identity.

A bounded fallback could repeat ambiguous casts against the original complete Bullet world while both backends exist. It would need criteria for detecting missed tangencies as well as reported contacts and a separate performance check. It would preserve a Bullet dependency and cannot establish standalone Jolt parity. No bounded Jolt-only rule has demonstrated equivalence. Keep these failures blocking cutover and measure any future proposal against the unchanged traces.
