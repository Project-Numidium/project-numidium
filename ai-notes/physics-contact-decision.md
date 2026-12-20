# Phase 7 contact decisions

## Resolved since a0f41a125a

No runtime fallback. The former Bullet retry on ties and dual-query partition were removed. Bullet is the temporary default and development control until the strict gates permit a standalone Jolt build. The experimental binaries still link legacy Bullet subsystems.

The one approved change covers departure from touching walkable support. On the Guild rug the initial depth was 0.0000038147 units at the cylinder bottom. Jolt now discards that candidate before closest-hit selection only at fraction zero, within Jolt's own collision tolerance for depth and bottom contact, on a walkable normal under the caller's slope limit, and with no motion into the normal. Downward approaches, overlap recovery, new impacts and radius-8 sphere casts keep their previous tests. No global tolerance, asset lookup or second cast is involved.

The Guild route now passes, including the second obstruction checks and the original dedicated animation script. A horizontal sweep across the entire rug hits its far edge in both controls after about 22.4 units. The rising sweep clears this edge and must hit a wall beyond it. This distinction prevents a false pass from ignoring the entire rug.

## Remaining decisions before cutover

- The stair tangent is a vertical obstruction, outside the walkable support rule. Should the character stop at Y 39.8 like the current Bullet control, or climb the 16-unit step at tick 24? No new stair behavior has been approved. Treating all tangent sides as blocking broke slope and support tests.
- At effectively simultaneous supports and targets, must the previous identity always win? A fixed lowest-ID or insertion-order rule disagrees on neighboring seam samples. Preferring prior support would change observable identity.
- An initially embedded radius-8 sphere can hit a parallel face or continue to the next surface. Ignoring all such faces raised the exterior failures to seven targets and eleven distances. These casts do not qualify for the character support rule.

Keep all three groups blocking. The unresolved observations follow, including the original rug failure for comparison.

## Measurements at a0f41a125a

| Case | Smallest reproduction | Measured impact |
|---|---|---|
| Leaving the floor | Balmora, Guild of Mages, rug placement 56841 alone (meshes/f/furn_rug_02.nif). Cylinder radius 16, height 120, centered at (-467, -298.409882, -189.709869). Sweep to Y -302.25528 or raise Z by 0.4, 2 or 34. | Bullet misses all four. Jolt blocks all four at fraction zero with normal about (0, -0.000000163, 1). Both agree on the downward contact and the approach from ten units above. In four dedicated runs (one instrumented), the Jolt pair starts walking and never reaches the expected backward run. The Bullet control and both mixed pairs reached it. |
| Grazing a stair | Same cylinder from (0, 40, 61) to (0, 40, 95). Riser center (0, 80, 8), half extents (80, 24, 8). | Bullet blocks at fraction zero with normal Z around -4.44e-14. Jolt clears the riser. Four of twelve tangent probes differ. At tick 24, feet Y/Z are 39.8/1 vs 41.67/17. Error exceeds 0.1 on 96/120 ticks, peaks at 16.11 and ends at 1.87. |
| Support identity | Two touching flat boxes meet at Y 62. Sweep the same cylinder from Z 61 to -3 at Y 53.3333435. | Both reach the floor at approximately 1/64. Bullet selects body 1, Jolt body 2. Support differs on ticks 32, 33 and 39 of 120 with zero position error. A script checking what the actor stands on could observe this. |
| Radius-8 target | Census Office origin 481437, targets 481431/481434. In Seyda Neen use 113846 and 113980 as probe origins. | One of 80 indoor probes changes target at nearly equal distance. Two of 233 exterior probes hit at zero instead of about 121.50 and 42.66 units along the cast. The affected IDs change from 113846 to 113825 and 113973 to 113828. |

These counts describe selected tests. Live gameplay incidence is unknown. Across the original fixtures 22/24 movement cases pass, all 12 interaction targets match, all 313 placement rays match, and no installed radius-8 hit/miss changes. The extra Guild route is outside that sample. Target changes in physical sweeps do not establish that players activate a different object. At that checkpoint the experimental runtime kept visual activation on Bullet.
