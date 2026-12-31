# GSRC experiment plan — 2026-12-31

Purpose: separate the two-block force balance, the adaptive penalty rule and the
stochastic enhancements. This is an independent PyTorch study, not the authors'
implementation. Keep the protected `rbsm` and `rbsm-experiments` tips unchanged.
Work on `rbsm-paper-audit`, using named cases with shared data rather than
separate copies of the solver. Never tune settings on the validation designs.

## Protocol before collecting results

1. **Toy checks.** Differentiate two equal blocks with one two-pin net on the
   active x axis. Check inward/outward distance changes with fixed, signed,
   magnitude and stronger weights, both ID orders. Add an asymmetric third
   block or terminal connection. Check both order dependence and cancellation
   of internal forces. Distinguish the static objective from two split steps.
2. **Deterministic development.** On Michigan GSRC HARD n10/n30, use five
   identical starts per case (seeds 67–71), full batch, no mean or noise,
   constant soft boundary weight 1000. Compare fixed pair weights 1000 and
   10000, printed signed endpoint ratios, absolute ratios, running maxima of
   absolute weights starting at 1000, multipliers, and a symmetric relative
   slope control. Include a positive violation-driven continuation alternative.
   Log both half-steps, pair signs, gradient norms and layout snapshots.
3. **Reintroduce one ingredient at a time.** Freeze the selected pair rule;
   compare the sum, per-block average, scaled and decaying mean terms, and
   once-per-outer application. Separately compare uniform, degree-weighted
   (T=1 and 10), early sampled then full, Gaussian noise, and combinations.
   Use independent random streams for coordinates, sampling and noise. Include
   an earlier-paper interpretation as a diagnostic, not a claim of equivalence.
4. **Selection.** Use 100 outer × 25 inner steps, lr0=0.1, cosine schedule,
   no projection or early stopping. For each run require <2% summed pair
   intersection / total block area AND no outside blocks. Rank first by the
   number of successful starts over both development designs, then by the
   geometric mean of per-design median HPWL / input HPWL. Do not select by
   wirelength alone when overlap differs. Keep deterministic and enhanced
   winners (if distinct) and the fixed-10000 control. Record first feasible
   and best feasible snapshots separately from final states. Freeze the
   shortlist before accessing validation results.
5. **Validation.** Run unchanged settings on GSRC n50/n100 and, where feasible,
   n200/n300. Verify file counts and input HPWL before interpreting a run.
   Compare to published Table 2 pre-legalisation, not the legalised column.
   Use exact all-pairs tests or equivalent active-pair screening. No ISPD or
   OpenDB port until the small-case mechanism is understood. Do not contact
   authors automatically: prepare a concise reproducibility enquiry instead.
6. **Evidence.** Save machine-readable outcomes, plots, reproduction commands,
   failures and limitations. Check deterministic replay, label sensitivity and
   inactive endpoints. Separate paper rules from modifications. Leave the
   LaTeX report and both C++ solvers untouched.

## Shortlist frozen after development, before validation

The deterministic winner was `continuation` (10/10, 0.947164 geometric
ratio), slightly ahead of `fixed10000` (10/10, 0.956076). `noise` won
phase two (10/10, 0.944312) by a small margin. Validate those three on
n50/n100/n200/n300 without any tuning or early stopping. All start with
lr=0.1 and boundary weight 1000. Continuation multiplies an active pair's
previous weight by 1.25, capped at 10000, retaining weights across gaps.
The noise variant adds Algorithm 2 to both full-batch updates, with no
mean term or sampling. All are controls, not replicas of Algorithm 3.
