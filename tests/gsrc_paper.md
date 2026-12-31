# Reconstructing the RBSM examples — 2026-12-31

This is an independent diagnostic, **not** the authors' implementation and not a
claim of reproduced optimisation quality. The published input HPWL is reproduced
exactly. The final placements are not. The experiment deliberately leaves the
C++ placer, the GORDIAN hybrid and the LaTeX report untouched.

## Sources and reproduction

- Yue, Dai and Yu, [journal article](https://doi.org/10.1007/s10898-026-01619-4),
  especially pp. 868–875 and 884–890. [arXiv history](https://arxiv.org/abs/2412.20425),
  [v1 source](https://arxiv.org/src/2412.20425v1), [v2 source](https://arxiv.org/src/2412.20425v2).
  Both source bundles contain manuscript and figure files, not solver code.
- [Michigan GSRC HARD archive](https://vlsicad.eecs.umich.edu/BK/GSRCbench/HARD/).
  Read hard rectangles with fixed orientation. Convert lower-left coordinates
  to exact centres, keeping half-units. Fixed terminals are zero-size points
  for HPWL only. Do not randomly place them, include them in the block mean or
  subject them to overlap or boundary penalties.

From the paper-audit worktree, using Python with PyTorch and Matplotlib:

```sh
root=build/gsrc-paper
mkdir -p "$root/base" "$root/temp10"
curl -fsSL https://arxiv.org/src/2412.20425v2 -o "$root/arxiv.tar.gz"
for n in n10 n30; do
  for ext in blocks nets pl; do
    curl -fsSL "https://vlsicad.eecs.umich.edu/BK/GSRCbench/HARD/$n.$ext" \
      -o "$root/base/$n.$ext"
  done
  # Optional. Read Matplotlib rectangles as text; never execute PostScript.
  eps="${n}_placement_comparison.eps"
  tar -xOf "$root/arxiv.tar.gz" "$eps" > "$root/base/$eps"
done
cp "$root"/base/n*.{blocks,nets,pl,eps} "$root/temp10/"
python3 tests/gsrc_paper.py "$root/base"
python3 tests/gsrc_paper.py "$root/temp10" --temperature 10
```

Results: `trials.csv`, `n10-comparison.png`, `n30-comparison.png` in each
folder. Figures show seed 67; the CSV records all five starts, including the
first wire update, first split, first outer iteration and final state. Generated
outputs and third-party source files are not committed. The code checks baseline
HPWL, zero input overlap, rectangle dimensions, benchmark panel coordinates and
finite results. The EPS reader is specific to these v2 plots, not a general EPS
parser. Use the original [Fig. 3](https://link.springer.com/article/10.1007/s10898-026-01619-4/figures/3)
and [Fig. 4](https://link.springer.com/article/10.1007/s10898-026-01619-4/figures/4)
for the labels and compare to the reconstructed panels. Original plots have no
block IDs. IDs in our drawing assume the file order, checked against dimensions.

## Measured versus printed

| Check | n10 | n30 |
|---|---:|---:|
| Movable area / 800² | 34.64% | 32.59% |
| Terminals / nets / pins in archive | 69 / 118 / 248 | 212 / 349 / 723 |
| Input HPWL, ours and Table 2 | 64299 | 179811 |
| Figure 3(b) / 4(b) labels: HPWL, overlap area | 49836.9, 0 | 164375.4, 12.8 |
| EPS geometry replay: HPWL, pair area | 49804.8, 0 | 164284.3, 12.85 |
| Table 2: RBSM HPWL, overlap area | 56902, 7206 | 156761, 1896 |

The panels show dispersed blocks, not a centre pile. Panel HPWL differs slightly
from geometry replay (under 0.07%); the source does not identify why. Table 1
lists 743 pins for n30, whereas the archive header and degree sum both give 723.
Do not equate individual figure labels with Table 2. Section 5.3 states five runs
for the ablations, not that every figure is a mean. Only the lower row of Fig. 9
shows the separate legalisation results. Equation (8) is implemented as
`relu(1 - max(u, v))`, not the incompatible max-of-two-ReLUs on page 869.

## What was simulated

CPU PyTorch 2.15.0 float64. No GORDIAN, density field, projection, OpenDB or
legalisation. All 15 cases in each design and seed share uniform feasible
random centres, random keys and Gaussian samples. Five seeds 67–71, 100 outer
iterations at most, 25 split steps, cosine schedule and joint stopping as in
Algorithm 3, returning the previous iterate on termination. The following
choices are **not** resolved by the paper:

- One batch per inner step. Degree counts distinct neighbouring nets. Gumbel
  top-k samples ceil(M/5) nets without replacement, T = 1 or 10. Use the sampled
  sum as in Algorithm 3, not the unbiased estimator assumed in §4. Update the
  batch's movable owners; penalise pairs of active owners. The v2 LaTeX source
  comments out an early-sampling/late-full-batch idea at line 419; this is not
  evidence that the published runs used it.
- Descend as in (18), despite Algorithm 3's plus sign. Noise uses the full active
  gradient norm and a one-based global inner counter for both split updates.
- Add the §3.1.3 regulariser to the wire step, differentiated through the mean.
  `sum` uses α = 5 on the printed sum, `per_block` divides it by n, `scaled`
  divides it by 800 and `no_mean` removes it. The last three are controls.
- Compute full unregularised HPWL and penalty derivatives at the outer start.
  Signed ratios use the first endpoint, ignore zero components and fall back to
  1000 for a zero slope vector. Freeze weights for 25 steps. `abs` takes
  magnitudes; `fixed` sets both penalties to 10000 (Table 3 control), `initial`
  holds them at 1000. ReLU chooses zero at contact. Overlap is the sum of pair
  intersection areas divided by total movable area, not the union, so it can
  exceed 100%. No values in the table are percentages of the chip covered.

### Five-start medians: HPWL / overlap percentage, T = 1

| Case | n10 | n30 |
|---|---:|---:|
| Summed mean, signed | 41188 / 284.86% | 133670 / 844.65% |
| Per-block mean, signed | 41402 / 284.86% | 133395 / 745.17% |
| No mean, signed | 42647 / 236.82% | 142022 / 303.32% |
| No mean, absolute | 60118 / 12.90% | 172488 / 23.77% |
| No mean, fixed 1000 | 58735 / 13.54% | 177779 / 9.37% |
| No mean, fixed 10000 | 62698 / 0.15% | 186885 / 0.71% |
| Summed mean, fixed 10000 | 49129 / 229.83% | 147010 / 223.36% |

The full summed mean at the printed learning rate cancels the old coordinates
in a noiseless full wire step. In the figures' recovered placements its gradient
norm is approximately 298× and 208× the full HPWL gradient norm, respectively.
This is diagnostic, not a stationarity condition for the final annealed iterate.
Dividing by n removes that exact cancellation but does **not** fix long-run
collapse. Negative weights also reward overlap. Changing sampling temperature
alone does not rescue the summed/signed case. The fixed-10000, no-mean control
spreads cells, but does not match the published wirelength. Do not infer that
the authors used that control. Algorithm 3 does not specify where to apply the
mean field, and the paper does not specify the numerical reduction, clipping,
zero-denominator policy or temperature. The most useful next evidence would
be the authors' n10 run script and the logged first two split updates.
