# Full-batch overlap experiments — 2026-12-31

`rbsm_trial` is an opt-in comparison driver, not a change to `odb_hello`.
It reuses the HPWL and overlap subpasses but replaces adaptive weights with a
positive uniform pair weight and the boundary penalty with projection of each
movable centre onto its feasible interval. This is not Algorithm 3. Net sampling
and noise are off. Runs default to seed 67, use fixed IOs and 25 split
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
# Arguments: ODB, initial rate, mean-field alpha, first gamma, last gamma, outer count, optional seed.
GP_TRACE_DIR="build/traces/gcd-$(date +%Y%m%d-%H%M%S)" \
  build/Release/rbsm_trial "$odb" 10 0 200000 200000 1000
```

CSV output: rate, alpha, first gamma, last gamma, outer count, seed, centre HPWL (µm),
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

## Multi-seed comparison — 2026-12-31

We screened 12 (rate, first weight, last weight) settings on seeds 67–71.
With weights expressed in thousands: constant 200 at rates 10, 20, 40;
constant 100 at 20, 40, 80; constant 125 at 40; 50→100, 50→150, 75→150
and 100→150 at 40; 75→125 at 60. Of those with zero intersections on all
five starts, 40 / 50000 / 150000 had the lowest median centre HPWL. The
50→100 variant had lower median HPWL but residual intersections in four runs.
We compared the selected schedule to the original trial on five more seeds:

| Setting | Seeds | Median centre HPWL (µm) | Zero-overlap runs |
|---|---|---:|---:|
| 10 / 200000 fixed | 67–71 | 8058.38 | 3/5 |
| 40 / 50000 → 150000 | 67–71 | 4786.73 | 5/5 |
| 10 / 200000 fixed | 72–76 | 7911.23 | 3/5 |
| 40 / 50000 → 150000 | 72–76 | 4782.94 | 4/5 |

No run ended outside the core. For the selected schedule, seed 72 had one
positive intersection (0.00000406 µm²). Results are before rounding. To repeat:

```sh
for seed in $(seq 67 76); do
  build/Release/rbsm_trial "$odb" 10 0 200000 200000 1000 "$seed"
  build/Release/rbsm_trial "$odb" 40 0 50000 150000 1000 "$seed"
done
```
