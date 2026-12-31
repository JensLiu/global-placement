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
# ODB, initial rate, mean-field alpha, first gamma, last gamma, outer count, [seed|--gordian].
GP_TRACE_DIR="build/traces/gcd-$(date +%Y%m%d-%H%M%S)" \
  build/Release/rbsm_trial "$odb" 10 0 200000 200000 1000
```

CSV output: rate, alpha, first gamma, last gamma, outer count, seed or `gordian`, centre HPWL (µm),
overlapping pairs, summed intersection area (µm²), percentage of total physical
area, outside-core movable count, density strength. Fixed/fixed pairs and virtual IO footprints
are excluded. Append `--write-db PATH` to export a new ODB for legalisation;
the reported centre metrics are still computed before DBU rounding.

On this GCD seed, 10 / 0 / 200000 / 200000 gave 7812.60 µm with zero positive
intersections and no outside footprints. At the same rate, constant 100000
gave 10435.66 µm and four pairs; 50000 → 500000 gave 11337.98 µm and zero pairs.
The original `rbsm` commit 5b503ad gave 13286.36 µm and 589 pairs at its own
rate of 0.1. Several controls differ; do not attribute the improvement to one
parameter or assume these DBU-dependent weights transfer. No site alignment,
row legality, routability or generalisation to other designs was tested in that
initial sweep. See the separate legalised comparison below.

## One-command hybrid benchmark — 2026-12-31

From the `rbsm-experiments` checkout, run `make bench-hybrid picorv32`.
From the original checkout use the linked worktree instead:

```sh
make -C .worktrees/rbsm-experiments bench-hybrid picorv32
# Shorter check, not the 1000-step result:
make -C .worktrees/rbsm-experiments bench-hybrid picorv32 HYBRID_STEPS=25
```

The target builds `rbsm_trial`, uses the same ORFS `3_2` checkpoint with
fixed IOs for all placements, and compares plain GPL, routability-driven GPL,
GORDIAN alone and GORDIAN plus projected refinement. It defaults to four
OpenMP threads, `HYBRID_RATE=40`, `HYBRID_GAMMA_START=50000`,
`HYBRID_GAMMA_END=150000`, `HYBRID_STEPS=1000` and no mean field. To use the
lower GCD rate, run `make bench-hybrid gcd HYBRID_RATE=6.726` here.

The linked worktree can reuse ORFS results and `build/editor-deps` from the
primary checkout. Outputs stay local. The printed run directory contains
`scorecard.txt`, `compare_layout.png` and `compare_metrics.png`/`.pdf`.
See `{GORDIAN,Hybrid}/bench/heatmaps/legal_rudy.csv` for the raw bin values.
Supply a fresh `TRACE_DIR` to name the run. This command stores the final
placements, not per-iteration traces, so the two trial GP times appear as `-`.
Use the direct command below to trace refinement. `make bench` is unchanged.

## Optional density spreading — 2026-12-31

```sh
make bench-hybrid picorv32 HYBRID_DENSITY=10
make bench-hybrid gcd HYBRID_RATE=6.726 HYBRID_DENSITY=10
```

Or pass `--density 10` after the seed or `--gordian` and before `--write-db`.
Zero (default) preserves the original hybrid. The strength is a multiplier,
not a target percentage. The GORDIAN control always has zero refinement steps.

The original control penalises intersecting pairs, but a bin can be nearly
full without any intersections. Unlike GORDIAN, the projected trial no longer
constrains regional centres of gravity. HPWL can therefore draw whole clusters
into tight neighbourhoods. A rising **local** density does not mean the total
cell area has changed. Nor is density the same as estimated routing demand:
shorter wires can reduce RUDY even when cells become more concentrated.

The new [field](../src/rbsm/density_field.hpp) uses equal rectangular bins
approximately 7 µm wide and high (1–128 per axis). Each movable contributes
its clipped footprint fraction. Fixed footprints subtract from capacity;
virtual IOs do not occupy area. Subtract the mean utilisation times each
bin's free capacity, then solve a discrete Poisson equation with no flux at
the walls and zero constant mode using separable cosine transforms. Refresh
the potential once per outer iteration and interpolate its gradient at the
current centres in each of the 25 wirelength updates. Local overlap correction
and core projection remain unchanged. This is an experimental extension, not
a term specified in the RBSM paper.

The scorecard measures OpenROAD's independent global-placement heatmap, not
the internal solver bins. `GP σ` is the area-weighted standard deviation in
percentage points. `GP>80%` is the share of area in bins above 80% utilisation.
OpenROAD omits empty bins; both metrics use the shared map extent including
GPL, with missing area counted as zero. RUDY and pin HPWL are measured after
legalisation. Do not compare a bare average over nonempty bins.

### Density sweep results

Nangate45, 1000 outer steps, 25 inner steps, GORDIAN start, four OpenMP
threads, α = 0, γ = 50000 → 150000. Rate 40 for PicoRV32, 6.726 for GCD.
For each design compare with its own zero-strength control. All passed
OpenROAD `check_placement` after legalisation. Wirelength is legalised pin
HPWL in µm; RUDY is estimated demand, not global routing overflow.

| Design | Strength | GP σ (pp) | Area >80% | Legal HPWL | RUDY bins >100% |
|---|---:|---:|---:|---:|---:|
| PicoRV32 | 0 | 31.03 | 41.13% | 302840 | 5.86% |
| PicoRV32 | 2 | 15.01 | 9.65% | 344337 | 4.68% |
| PicoRV32 | 5 | 9.67 | 1.71% | 354123 | 4.39% |
| PicoRV32 | 10 | 7.23 | 0.21% | 360507 | 4.52% |
| PicoRV32 | 20 | 6.16 | 0.00% | 365428 | 5.35% |
| GCD | 0 | 25.39 | 27.70% | 3618 | 0.00% |
| GCD | 2 | 22.41 | 18.47% | 3689 | 0.00% |
| GCD | 5 | 14.89 | 9.23% | 3721 | 0.00% |
| GCD | 10 | 12.93 | 0.00% | 3762 | 0.00% |
| GCD | 20 | 12.18 | 0.00% | 3794 | 0.00% |

The most uniform placement is not the least congested. Strength 5 reduced
PicoRV32's estimated overloaded bins from 394 to 295 at 16.9% extra wirelength.
The field is opt-in. A useful next experiment is to penalise only excess above
a capacity threshold rather than seeking uniform density everywhere.

## GORDIAN initialisation — 2026-12-31

Pass `--gordian` instead of the optional seed. The driver runs the existing
GORDIAN solver to completion on the very same `ModuleRegistry`, then refines
those double-precision centres. There is no ODB write/read, randomisation or
projection between stages. GORDIAN diagnostics go to stderr and `GP_TRACE_DIR`
is reserved for the trial: frame 0 is the unmodified hand-off, including any
out-of-core cells. Projection first runs after a complete split step. Use zero
outer iterations to export the GORDIAN-only control. The normal `odb_hello`
entry point and both solvers are unchanged.

```sh
export OMP_NUM_THREADS=4
build/Release/rbsm_trial "$odb" 4 0 50000 150000 0 --gordian
GP_TRACE_DIR="build/traces/gcd-warm-$(date +%Y%m%d-%H%M%S)" \
  build/Release/rbsm_trial "$odb" 4 0 50000 150000 25 --gordian
```

To compare legalised results, substitute `--gordian` for the seed in the
benchmark below. Use distinct output directories for the control and each
refinement. Keep the rate, weight schedule and number of outer iterations
identical when comparing the start alone.

### Warm-start results

Legalised all-non-supply pin HPWL (µm) on the same `3_2_place_iop.odb` inputs,
with four OpenMP threads, fixed IOs and the benchmark below. Matched trials
used `40 0 50000 150000 1000` with either a seed or `--gordian`.

| Design | Random median | GORDIAN only | GORDIAN + projected refinement | Plain GPL |
|---|---:|---:|---:|---:|
| GCD | 4819.25 | 4398.04 | 4357.80 | 2994.31 |
| PicoRV32 | 901526.70 | 485505.32 | 302839.66 | 231960.52 |

GORDIAN is deterministic here; random medians use the seeds listed in the
legalised comparison. All four GORDIAN-based entries passed `check_placement`.
The refinement budget is matched, not total compute: the hybrid also runs
GORDIAN. On PicoRV32 the full hybrid took about 332 seconds including ODB I/O
and reporting, versus 7 seconds for the GORDIAN-only control in this run.
The remaining 155 pre-legalisation intersections summed to 0.047% of total
physical area; the legaliser moved cells by 0.35 µm on average.

Sensitivity check: setting the initial rate to core width in DBU divided by
10000 (6.726 and 46.208 respectively) gave 3728.22 and 349689.93 µm after
250 outer iterations. On GCD the 1000-iteration result at 6.726 was 3618.31 µm.
These are tuning experiments, not evidence of a universal learning rate.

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

## Legalised comparison — 2026-12-31

Use the same `3_2_place_iop.odb` for GPL and the trial. Compare `legal_hpwl_um`
in `bench.json`, not the trial's centre-based CSV. The benchmark measures all
non-supply nets using pin locations and runs `detailed_placement` followed by
`check_placement`. DPO and mirroring are a separate, secondary comparison.
The commands below use the `base` variable defined above. Leave `GP_TRACE_DIR`
unset for these runs to avoid writing 1001 full snapshots per design.

```sh
flow="$base/OpenROAD-flow-scripts/flow"
design=picorv32  # or gcd
seed=67
run="build/quality/$design-$seed-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$run"
odb="$flow/results/nangate45/$design/base/3_2_place_iop.odb"
build/Release/rbsm_trial "$odb" 40 0 50000 150000 1000 "$seed" \
  --write-db "$run/global_placement.odb"
python3 scripts/bench.py reference --design "$design" --orfs "$flow"
python3 scripts/bench.py evaluate "$run" --design "$design" --orfs "$flow"
python3 scripts/bench.py report "$run" --design "$design" --orfs "$flow"
```

The trial uses random starting coordinates, whereas plain GPL uses
`-force_center_initial_place` and the ORFS target density. The additional
input-only control legalises the coordinates already in the 3_2 checkpoint;
these include prior OpenROAD placement work, not a random start.

Nangate45, trial medians over GCD seeds 67–76 and PicoRV32 seeds 67, 72,
76. All 13 passed `check_placement` **after** legalisation. Plain GPL used
0.77 and 0.64 target density respectively. No netlist changes.

| Design | Trial legal HPWL (µm) | GPL legal (µm) | Input legal (µm) | Trial / GPL | Trial / GPL after DPO |
|---|---:|---:|---:|---:|---:|
| GCD | 4819.25 | 2994.31 | 3106.80 | 1.61 | 1.41 |
| PicoRV32 | 901526.70 | 231960.52 | 236935.13 | 3.89 | 3.78 |

GCD's median legalisation displacement (median of each run's mean) was 0.19 µm
versus GPL's 0.71 µm, but wirelength was worse even for the best seed.
PicoRV32 had 7.13–7.23% summed pair area and mean displacements of 3.60–3.79 µm
versus GPL's 0.66 µm. Pre-legalisation, the central half-width × half-height
rectangle contained 45.3–45.6% of the movable footprint area (sum of clipped
cell areas divided by total movable area), versus GPL's 24.9%. For each seed,
summing legalised net lengths for 2–5-pin nets and subtracting GPL's sum
accounts for about 69–70% of the PicoRV32 wirelength gap. Per-net CSV lengths
now use floating-point division; re-export old CSVs before using this breakdown.
The aggregate HPWL calculation already used floating-point division.

The rate/weight schedule did not transfer well. Optimise for legal HPWL and
monitor spatial density, not just intersection area. These runs say nothing
about timing closure or routing success.
