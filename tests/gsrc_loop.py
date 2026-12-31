"""Controlled GSRC study, separate from the paper and the C++ solvers.

Run from the audit worktree. See gsrc_plan.md and gsrc_loop.md.
"""
import argparse
import csv
import json
import math
import statistics
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

import torch

from gsrc_paper import Design, SIDE, grad

DEV = ('n10', 'n30')
HOLDOUT = ('n50', 'n100', 'n200', 'n300')
SEEDS = range(67, 72)
RULES = ('fixed1000', 'fixed10000', 'signed', 'absolute', 'running',
         'double', 'quadruple', 'relative', 'continuation')


@dataclass(frozen=True)
class Case:
    name: str
    rule: str
    mean: str = 'off'
    sampling: str = 'full'
    noise: bool = False


def enhancements(rule):
    return [Case('control', rule),
            *[Case(f'mean_{m}', rule, mean=m) for m in
              ('sum', 'average', 'scaled', 'decay', 'once')],
            *[Case(f'batch_{s}', rule, sampling=s) for s in
              ('uniform', 'T1', 'T10', 'T10_full')],
            Case('noise', rule, noise=True),
            Case('T10_noise', rule, sampling='T10', noise=True),
            Case('T10_full_noise', rule, sampling='T10_full', noise=True),
            Case('scaled_T10_noise', rule, 'scaled', 'T10', True),
            Case('signed_sum_T1_noise', 'signed', 'sum', 'T1', True)]


def pair_weights(rule, h_i, h_j, slopes, previous):
    """Selected component ratios, omitting zero denominators. All detached."""
    if rule.startswith('fixed'):
        return torch.full_like(previous, float(rule[5:]))
    active = slopes.any(-1)
    if rule == 'continuation':
        return torch.where(active, (previous * 1.25).clamp_max(10000), previous)
    den = slopes.masked_fill(slopes == 0, 1)
    if rule == 'relative':
        # On one active axis the two endpoints separate at twice the speed
        # of one endpoint. Only resist relative closing, with a 2x margin.
        ratio = -(h_i - h_j) / den
    else:
        ratio = h_i / den
        if rule != 'signed':
            ratio = ratio.abs()
    weight = ratio.masked_fill(slopes == 0, -math.inf).amax(-1).ceil()
    weight *= {'double': 2, 'quadruple': 4}.get(rule, 1)
    weight = torch.where(active, weight, 1000.)
    if rule == 'running':
        weight = torch.maximum(previous, weight)
    if rule == 'relative':
        weight = weight.clamp_min(1000)
    return weight


def toy():
    # A at 0, B at 50. Add B--C with C at 250 to cancel B's wire gradient.
    records = []
    for count in (2, 3):
        for reverse in (False, True):
            i, j = (1, 0) if reverse else (0, 1)
            x = torch.tensor([0., 50., 250.][:count], requires_grad=True)
            h = grad((x[1:] - x[:-1]).abs(), x)
            slopes = grad((1 - (x[i] - x[j]).abs() / 100).relu(), x)
            for rule in ('fixed50', 'fixed100', 'fixed200', 'signed', 'absolute', 'double'):
                gamma = pair_weights(rule, h[i:i+1], h[j:j+1], slopes[i:i+1], torch.tensor(1000.))
                mid = x.detach() - .1 * h
                mid.requires_grad_()
                force = grad(gamma * (1 - (mid[i] - mid[j]).abs() / 100).relu(), mid)
                assert abs(force.sum().item()) < 1e-12
                end = mid.detach() - .1 * force
                distance = (end[1] - end[0]).item()
                expected = 50 - .1 * (h[1] - h[0]).item() + .002 * gamma.item()
                assert abs(distance - expected) < 1e-10
                records.append(dict(blocks=count, first='B' if reverse else 'A', rule=rule,
                                    gamma=gamma.item(), initial=50., wire=float(mid.detach()[1]-mid.detach()[0]),
                                    final=distance))
    return records


def random_rows(fn, generators, *shape):
    return torch.stack([fn(shape, generator=g) for g in generators])


def streams(offset):
    return [torch.Generator().manual_seed(s + offset) for s in SEEDS]


def initial(d):
    return d.size / 2 + random_rows(torch.rand, streams(0), d.n, 2) * (SIDE - d.size)


def sample(d, mode, generators):
    u = random_rows(torch.rand, generators, d.count).clamp_min(1e-15)
    logits = -(-u.log()).log()
    if mode != 'uniform':
        logits += d.degree / (1 if mode == 'T1' else 10)
    selected = logits.topk(math.ceil(d.count / 5), dim=1).indices
    return torch.zeros_like(logits, dtype=torch.bool).scatter_(1, selected, True)


def step(z, loss, active, lr, k, noise):
    g = grad(loss, z) * active[..., None]
    norm = g.norm(dim=(1, 2))
    if noise:
        eta = random_rows(torch.randn, noise, z.shape[1], 2) * active[..., None]
        g += (0.2 / k**3) * norm[:, None, None] * eta
    return z.detach() - lr * g, norm


def penalty(d, z, active, weights):
    # Screen only zero terms. ReLU has slope zero at contact in PyTorch.
    both = active[:, d.i] & active[:, d.j]
    with torch.no_grad():
        hit = ((z[:, d.i] - z[:, d.j]).abs() < d.radius).all(2) & both
        row, pair = hit.nonzero(as_tuple=True)
    delta = z[row, d.i[pair]] - z[row, d.j[pair]]
    hats = (1 - (delta.abs() / d.radius[pair]).amax(1)).relu()
    return (weights[row, pair] * hats).sum() + 1000 * (d.boundary(z) * active).sum()


def mean_multiplier(mode, n, outer, inner, steps):
    return {'off': 0., 'sum': 5., 'average': 5 / n, 'scaled': 5 / SIDE,
            'decay': 5 * (1 - outer / steps), 'once': 5. if inner == 0 else 0.}[mode]


def write_rows(path, rows):
    with path.open('w', newline='') as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


@lru_cache(maxsize=1)
def design(path, name):
    return Design(path, name)


def run_job(job):
    path, output, name, case, steps = job
    torch.set_num_threads(1)
    torch.set_default_dtype(torch.float64)
    d = design(path, name)
    z = initial(d)
    previous = torch.full((len(SEEDS), len(d.i)), 1000.)
    sampling = streams(10000)
    noise = streams(20000) if case.noise else None
    incidence = d.incidence.double()
    all_active = torch.ones(z.shape[:2], dtype=torch.bool)
    coverage = torch.zeros(len(SEEDS), d.count, dtype=torch.bool)
    history, snapshots = [], {}
    lr = .1
    for outer in range(steps):
        z.requires_grad_()
        h = grad(d.lengths(z), z)
        delta = (z[:, d.i] - z[:, d.j]).detach().requires_grad_()
        hat = d.hat(delta)
        slopes = grad(hat, delta)
        weights = pair_weights(case.rule, h[:, d.i], h[:, d.j], slopes, previous)
        previous = weights
        touching = hat.detach() > 0
        count = touching.sum(1)
        negative = (touching & (weights < 0)).sum(1)
        zero = (touching & (weights == 0)).sum(1)
        wire_norm = torch.zeros(len(SEEDS))
        penalty_norm = torch.zeros(len(SEEDS))
        full = case.sampling == 'full' or (case.sampling == 'T10_full' and 2 * outer >= steps)
        if full:
            coverage.fill_(True)
        if outer == 0:
            snapshots['input'] = z[0].tolist()
        for inner in range(25):
            k = 25 * outer + inner + 1
            active = all_active
            z.requires_grad_()
            wire = d.lengths(z)
            if not full:
                batch = sample(d, case.sampling, sampling)
                coverage |= batch
                active = batch.double() @ incidence > 0
                wire = wire * batch
            alpha = mean_multiplier(case.mean, d.n, outer, inner, steps)
            loss = wire.sum()
            if alpha:
                loss = loss + alpha * (z - z.mean(1, keepdim=True)).square().sum()
            mid, norm = step(z, loss, active, lr, k, noise)
            wire_norm += norm
            if inner == 0:
                mid_metrics = d.measure(mid)
                if outer == 0:
                    snapshots['first_wire'] = mid[0].tolist()
            mid.requires_grad_()
            z, norm = step(mid, penalty(d, mid, active, weights), active, lr, k, noise)
            penalty_norm += norm
            if inner == 0:
                split_metrics = d.measure(z)
                if outer == 0:
                    snapshots['first_split'] = z[0].tolist()
        hpwl, overlap, outside = d.measure(z)
        assert torch.isfinite(z).all() and torch.isfinite(weights).all()
        if outer in (0, steps // 2 - 1, steps - 1):
            snapshots[str(outer + 1)] = z[0].tolist()
        for r, seed in enumerate(SEEDS):
            w = weights[r, touching[r]]
            history.append(dict(design=name, case=case.name, seed=seed, outer=outer + 1,
                                lr=lr, hpwl=float(hpwl[r]), ratio=float(hpwl[r]) / d.input_hpwl,
                                overlap=float(100 * overlap[r] / d.area), outside=int(outside[r]),
                                first_wire_hpwl=float(mid_metrics[0][r]), first_wire_area=float(mid_metrics[1][r]),
                                first_split_hpwl=float(split_metrics[0][r]), first_split_area=float(split_metrics[1][r]),
                                wire_norm=float(wire_norm[r] / 25), penalty_norm=float(penalty_norm[r] / 25),
                                pairs=int(count[r]), negative=int(negative[r]), zero=int(zero[r]),
                                median_gamma=float(w.median()) if len(w) else '',
                                nets_seen=int(coverage[r].sum())))
        lr = .05 * (1 + math.cos(math.pi * outer / steps))
    prefix = output / f'{name}-{case.name}'
    write_rows(prefix.with_suffix('.csv'), history)
    prefix.with_suffix('.json').write_text(json.dumps(snapshots))
    summary = []
    for seed in SEEDS:
        rows = [row for row in history if row['seed'] == seed]
        good = [r for r in rows if feasible(r)]
        summary.append({**rows[-1], 'first_feasible': good[0]['outer'] if good else '',
                        'best_feasible_hpwl': min((r['hpwl'] for r in good), default='')})
    return summary


def feasible(row):
    return row['overlap'] < 2 and row['outside'] == 0


def rank(rows, cases):
    scores = []
    for case in cases:
        subset = [r for r in rows if r['case'] == case.name]
        success = sum(map(feasible, subset))
        ratios = [statistics.median(r['ratio'] for r in subset if r['design'] == n) for n in DEV]
        scores.append(dict(case=case.name, success=success, geometric_ratio=statistics.geometric_mean(ratios)))
    return sorted(scores, key=lambda r: (-r['success'], r['geometric_ratio']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('data', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('phase', choices=['pair', 'enhance', 'validate'])
    parser.add_argument('--workers', type=int, default=4)
    parser.add_argument('--steps', type=int, default=100)
    args = parser.parse_args()
    if min(args.workers, args.steps) <= 0:
        parser.error('Workers and steps must be positive')
    torch.set_default_dtype(torch.float64)
    out = args.out / args.phase
    out.mkdir(parents=True, exist_ok=False)
    designs = DEV
    if args.phase == 'pair':
        write_rows(out / 'toy.csv', toy())
        cases = [Case(rule, rule) for rule in RULES]
    else:
        rule = json.loads((args.out / 'pair' / 'winner.json').read_text())['rule']
        cases = enhancements(rule)
        if args.phase == 'validate':
            designs = HOLDOUT
            winner = Case(**json.loads((args.out / 'enhance' / 'winner.json').read_text()))
            cases = [Case('control', rule)]
            if rule != 'fixed10000':
                cases.append(Case('fixed10000', 'fixed10000'))
            if winner.name != 'control':
                cases.append(winner)
    print(args.phase, designs, cases, flush=True)
    jobs = [(args.data, out, name, case, args.steps) for name in reversed(designs) for case in cases]
    results = []
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        for summary in pool.map(run_job, jobs):
            results.extend(summary)
            print(summary[0]['design'], summary[0]['case'], sum(map(feasible, summary)), flush=True)
    write_rows(out / 'final.csv', results)
    if designs == DEV:
        scores = rank(results, cases)
        write_rows(out / 'ranking.csv', scores)
        best = next(c for c in cases if c.name == scores[0]['case'])
        (out / 'winner.json').write_text(json.dumps(vars(best), indent=2) + '\n')
        print('Selected:', best)


if __name__ == '__main__':
    main()
