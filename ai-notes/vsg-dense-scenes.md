# Vulkan performance and lighting work after the VSG migration

This sequence follows the paged scenery and frame recording work in `9e4d47ad07` and `c3219d0b7c`. The phase numbers here refer to the subsequent dense scene review. Work in batches of three and measure each change with the same assets, camera path and graphics settings.

## Phases 1–3

1. **Pass profiling.** Set `NUMIDIUM_VSG_PROFILE=1` to log CPU stages, GPU preparation, shadows, reflection and main rendering. The main interval includes compositing and UI. Read queries after the existing frame fence. The intervals describe ordered GPU completion points, so drivers may overlap work between passes. Compare total frame intervals separately.
2. **Foliage and transparency.** Shadow maps draw alpha coverage with GPU-compacted instances and omit additive effects. Full-coverage alpha tests can use the opaque path. Mixed transparent depth bands keep the VSG ordering of actors, hair, particles and scenery. Within a band, compatible runs of 6–32 paged entries use GPU depth ranking and indirect draws. Short runs stay direct. Main and reflection have separate input lists in each fenced frame slot. The foreground water replay reuses the main list.
3. **Paged Hi-Z.** Large solid, stationary triangles populate a conservative 128 × 64 reversed-depth buffer. Four levels cover the current main view. A missing sample, an uncertain near-plane test or an uncovered cell keeps the bound visible. Page and placement tests use the pyramid. Reflections, maps and shadow views never read the main camera's depth. Unchanged static views reuse their results. Transparent ordering can still change as other objects move.

## Reproduction

Use a RelWithDebInfo client and the stock Morrowind Data Files directory. The scripts create disposable profiles under `ai-tests/`. Pass the binary as `--numidium` and the data directory as `--data`.

- `scripts/test_vsg_dense.py --variant normal frustum direct` runs 240 warm-up and 480 measured frames at each of Balmora and Seyda Neen. Compare median and 95th percentile frame intervals alongside the pass means in `metrics.json`. The frustum variant disables both model and page occlusion. The direct variant bypasses paged batching.
- `scripts/test_vsg_paging.py --check-occlusion` compares four fixed angles against both direct and frustum-only rendering. It also checks that the main and reflected bins merge draws. The optional `NUMIDIUM_VSG_OCCLUSION_STATS` counter counts rejected bounds, including regions and individual instances. Keep it off when measuring GPU speed.
- `scripts/test_vsg_exteriors.py --cycles 3 --effects --night` checks paging, weather and repeated transitions. Use `scripts/test_vsg_interiors.py` for the Morrowind and Oblivion interior and resize checks.

## Subsequent batches

- **4–6.** Optimize shadow caster work and caching, restrict reflections to visible water, then evaluate descriptor indexing and indirect command compaction.
- **7–9.** Consolidate terrain material passes, update GPU page allocations incrementally, then implement clustered forward lighting.
- **10–12.** Introduce linear HDR and tone mapping, ambient occlusion and contact shadows, then improve material response and shadow filtering.
- **13–14.** Evaluate atmospheric lighting and finish performance, compatibility and visual checks.

Keep game-specific art direction outside the shared Vulkan implementation. Evaluate changes to lighting against a classic reference before changing the defaults.
