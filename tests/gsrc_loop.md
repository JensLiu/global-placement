# What stops the GSRC blocks from collapsing? — 2027-01-01

The [plan](gsrc_plan.md) was committed at `eb981d9` before the runs. The
shortlist was frozen at `8bac239` before validation. This is an independent
study of pair-weight rules, **not** a reproduction of Algorithm 3. It does not
use OpenDB, projection, density spreading, GORDIAN, or a legaliser. See the
[earlier paper audit](gsrc_paper.md) for the paper and the EPS reconstruction.

## Evidence

- [Toy splits](gsrc_results/toy.csv), [300 run records](gsrc_results/runs.csv),
  [60 five-seed summaries](gsrc_results/summary.csv).
- CPU PyTorch 2.15.0, float64, 800 × 800 GSRC HARD, fixed zero-size terminal
  anchors for centre HPWL. Each run uses 100 outer × 25 inner steps. No early
  exit, so the final iterate, not the best observed placement, is compared.
- Five matched feasible random starts (67–71) per case. The learning rate
  starts at 0.1 and follows Algorithm 3's post-iteration cosine update. Boundary
  weight is always 1000. Use the same signed, active-axis interpretation of
  (16) as the audit, with gamma=1000 when all selected slopes vanish. Gamma
  is frozen for each group of 25 splits. First move by HPWL; then recompute
  boundary and hat slopes and take one combined penalty step.
- Pass criterion: strictly below 2% summed positive pair intersection area
  divided by total movable area, and no footprint outside the core. This is
  **not** legality. It is also not the paper's separate HPWL stopping test.
  A pair area sum may count one point many times. Exact non-overlap is not a
  requirement; figures round small values. Table 2 uses whole input HPWL,
  whereas our unrounded values are 234281.5 on n50 and 937608.5 on n300.

## Two- and three-block diagnosis

Two movable blocks of width 100 at x = 0 and 50 have one attracting net and
one active pair. With rate 0.1, the wire step shortens d from 50 to 49.8 and
then d becomes 49.8 + 0.002γ. The signed ratio is −100 (d = 49.6), the
magnitude is 100 (d = 50) and twice the magnitude is 200 (d = 50.2).
This balance assumes both endpoints move and no contact/axis switch occurs.
It is not a general convergence argument.

Add a third block at 250 with net B–C. Then the B wire gradient cancels.
For A–B the magnitude rule yields 100 if A is first and zero if B is first:
final separation 50.1 versus 49.9 **without changing the physical problem**.
The symmetric relative rule addresses that dependence, but was insufficient
on its own. We do not know the authors' actual weight implementation.

## Pair-only screen

Full nets and all physical pairs, mean attraction and noise disabled. Median
HPWL and overlap below are separate medians, not necessarily a single seed.

| Pair weight | n10 HPWL | n10 overlap | n30 HPWL | n30 overlap | Passes / 10 |
|---|---:|---:|---:|---:|---:|
| Signed | 41014 | 284.86% | 129340 | 290.46% | 0 |
| Magnitude | 51818 | 33.32% | 155459 | 45.88% | 0 |
| Running maximum of magnitude | 53436 | 23.54% | 163929 | 24.56% | 0 |
| Fixed 1000 | 49904 | 34.67% | 163546 | 25.23% | 0 |
| Fixed 10000 | 59769 | 0% | 176820 | 0% | 10 |
| Per-pair continuation | 58852 | 0% | 176243 | 0.00021% | 10 |

`double` and `quadruple` multiply the rounded active magnitude. `running`
starts at 1000. `relative` takes the largest ceiling of −(h_i−h_j)/s_i
on active axes with a 1000 floor (twice the relative closing threshold in
the simple pair case). `continuation` starts at 1000 and multiplies each
pair's previous coefficient by 1.25 when the hat has a nonzero selected slope,
capped at 10000. Otherwise retain it. Newly encountered pairs have their own
history. This is our alternative, not printed in (16).

## Enhancement screen

With continuation fixed, compare one change at a time. `mean_sum` is the
printed sum with α=5 in the first half-step, `mean_average` divides by n,
`mean_scaled` divides by 800, `mean_decay` multiplies by 1−outer/100, and
`mean_once` uses the full sum only on the first split of each outer iteration.
Only the scaled version passed all 10 starts; the other four passed none.
`batch_*` selects ceil(M/5) nets without replacement by Gumbel top-k, using
either uniform keys or net-degree logits at T=1 or 10, without importance
correction. `T10_full` switches to full batches halfway. Activate sampled
owners and pairs of active owners. Gamma always uses full HPWL at outer start.
`noise` adds 0.2/k³ times the joint active gradient norm times a fresh standard
normal vector to each half-step; k is the one-based global split index. Separate
RNG streams use seed, seed+10000 and seed+20000. The `signed_sum_T1_noise`
diagnostic keeps the same boundary control; it is not the literal paper.

At T=1 the median distinct nets seen were 45/118 and 138/349; at T=10 all
were seen. No batch variant surpassed the full-batch control on the selection
criterion. Adding noise to the full batch improved the development geometric
ratio from 0.9472 to 0.9443. This small gain did not generalise.

## Held-out results

Pre-legalisation median HPWL. All 60 runs passed, with worst overlap
0.001346% or less. Only 37 of the 60 had exactly zero intersection area.

| Design | Table 2 RBSM | Fixed 10000 | Continuation | Continuation + noise |
|---|---:|---:|---:|---:|
| n50 | 199356 | 218491 | 219741 | 221746 |
| n100 | 328705 | 336671 | 348142 | 350370 |
| n200 | 571720 | 620248 | 623710 | 627449 |
| n300 | 694527 | 855616 | 818589 | 814333 |

Fixed 10000, continuation and continuation + noise gave geometric means of
per-design median HPWL/input of 0.8830, 0.8831 and 0.8867 respectively. Do
not interpret the first two as substantially different. Every run had higher
HPWL than Table 2, but the paper reports more overlap (0.30–1.39% on these
four cases). This is not a comparison at equal overlap or a claim about
legalised standard-cell quality. Use fixed 10000 as the simpler **GSRC
control**, not a universal penalty in DBU. The next comparison should vary
optimisation budget and measure the HPWL/overlap trade-off without selecting
an indiscriminate minimum-HPWL iterate.

## Reproduce from the paper-audit worktree

```sh
set -e
root=build/gsrc-loop
data=$root/data
out=$root/replay-$(date +%Y%m%d-%H%M%S)
mkdir -p "$data"
for n in n10 n30 n50 n100 n200 n300; do
  for ext in blocks pl nets; do
    curl -fsSL "https://vlsicad.eecs.umich.edu/BK/GSRCbench/HARD/$n.$ext" -o "$data/$n.$ext"
  done
done
python3 tests/check_gsrc_loop.py "$data" "$out/check"
for phase in pair enhance validate; do
  python3 tests/gsrc_loop.py "$data" "$out" "$phase" --workers 4
done
python3 tests/plot_gsrc_loop.py "$data" "$out"
```

Each phase refuses to overwrite an existing folder. Use a fresh output root.
The plotter verifies the fixed 100-step study. Raw CSVs contain both half-step
metrics for the first split of each outer step, mean gradient norms across
all 25 splits, sign counts on overlapping pairs at the outer start and final
outer-step metrics. `final.csv` includes first passing outer step and lowest
passing HPWL. JSON snapshots are for seed 67. `pair-layouts.png`,
`validate-layouts.png` and `trajectories.png` are generated in the output root.

## Draft author enquiry — not sent

Could you share the n10 script or one seeded run with initial coordinates,
first sampled net IDs, the first γ values and coordinates after the first two
half-steps? In particular, how is the mean term reduced and when is it applied?
Are pair ratios signed, clipped or accumulated across iterations? How do you
handle a zero derivative component and choose the endpoint? What are T, the
batch schedule, importance weights, iteration cap and the overlap metric used
for Table 2? Those details would let us distinguish model choices from
automatic-differentiation conventions.
