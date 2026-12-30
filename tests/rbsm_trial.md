# Full-batch overlap experiments — 2026-12-31

`rbsm_trial` is an opt-in comparison driver, not a change to `odb_hello`.
It reuses the HPWL and overlap subpasses but replaces adaptive weights with a
positive uniform pair weight and the boundary penalty with projection of each
movable centre onto its feasible interval. This is not Algorithm 3. Net sampling
and noise are off. All runs start with seed 67, fixed IOs, and use 25 split
steps per outer iteration with the solver's cosine schedule. The pair weight
changes geometrically from the first to the last outer iteration; equal values
keep it fixed. The budget is fixed, without early stopping.

From the experimental checkout, using the existing dependency cache and input:

```sh
base=$(git worktree list --porcelain | head -1 | cut -d' ' -f2-)
cache="$base/build/editor-deps"
cmake -S . -B build/Release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DGP_DEPENDENCY_CACHE="$cache" -DGP_EIGEN_SOURCE_DIR="$cache/eigen+"
cmake --build build/Release --target rbsm_trial -j4
odb="$base/OpenROAD-flow-scripts/flow/results/nangate45/gcd/base/3_2_place_iop.odb"
# Arguments: ODB, initial rate, mean-field alpha, first gamma, last gamma, outer count.
GP_TRACE_DIR="build/traces/gcd-$(date +%Y%m%d-%H%M%S)" \
  build/Release/rbsm_trial "$odb" 10 0 200000 200000 1000
```

CSV output: rate, alpha, first gamma, last gamma, outer count, centre HPWL (µm),
overlapping pairs, summed intersection area (µm²), percentage of total physical
area, outside-core movable count. Fixed/fixed pairs and virtual IO footprints
are excluded. The driver does not write an ODB.

On this GCD seed, 10 / 0 / 200000 / 200000 gave 7812.60 µm with zero positive
intersections and no outside footprints. At the same rate, constant 100000
gave 10435.66 µm and four pairs; 50000 → 500000 gave 11337.98 µm and zero pairs.
The original `rbsm` commit 5b503ad gave 13286.36 µm and 589 pairs at its own
rate of 0.1. Several controls differ; do not attribute the improvement to one
parameter or assume these DBU-dependent weights transfer. No site alignment,
row legality, routability or generalisation to other designs has been verified.
