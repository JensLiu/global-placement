"""Verify the complete study, then produce tables and visual comparisons."""
import argparse
import csv
import json
import math
from pathlib import Path
from statistics import median

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle
import torch

from gsrc_loop import DEV, HOLDOUT, SEEDS, design, feasible, initial, write_rows

# Yue, Dai and Yu, Table 2, HPWL before their separate legalisation step.
PAPER = dict(zip(DEV + HOLDOUT, [56902, 156761, 199356, 328705, 571720, 694527]))
COLOURS = {'signed': '#ab3845', 'absolute': '#b97602', 'fixed10000': '#2569ac',
           'continuation': '#087966', 'control': '#087966', 'noise': '#8953a8'}


def read(path):
    with path.open() as stream:
        return [{k: v if k in ('design', 'case') or not v else float(v)
                 for k, v in row.items()} for row in csv.DictReader(stream)]


def summarise(data, out):
    summary, runs = [], []
    for phase in ('pair', 'enhance', 'validate'):
        directory = out / phase
        final = read(directory / 'final.csv')
        designs = HOLDOUT if phase == 'validate' else DEV
        assert {r['design'] for r in final} == set(designs)
        for name in designs:
            d = design(data, name)
            for case in sorted({r['case'] for r in final}):
                group = [r for r in final if r['design'] == name and r['case'] == case]
                prefix = directory / f'{name}-{case}'
                snapshots = json.loads(prefix.with_suffix('.json').read_text())
                assert torch.equal(torch.tensor(snapshots['input']), initial(d)[0])
                history = read(prefix.with_suffix('.csv'))
                assert len(history) == len(SEEDS) * 100
                assert {r['seed'] for r in group} == set(SEEDS)
                for r in group:
                    seq = [s for s in history if s['seed'] == r['seed']]
                    assert [s['outer'] for s in seq] == list(range(1, 101))
                    assert all(math.isfinite(x) for s in seq for x in s.values() if isinstance(x, float))
                    assert all(r[k] == v for k, v in seq[-1].items())
                    ok = [s for s in seq if feasible(s)]
                    assert r['first_feasible'] == (ok[0]['outer'] if ok else '')
                    assert r['best_feasible_hpwl'] == min((s['hpwl'] for s in ok), default='')
                    runs.append(dict(phase=phase, design=name, case=case, seed=int(r['seed']),
                                     hpwl=round(r['hpwl'], 5), overlap_pct=round(r['overlap'], 9),
                                     outside=int(r['outside']), passes=int(feasible(r))))
                hpwl = median(r['hpwl'] for r in group)
                summary.append(dict(phase=phase, design=name, case=case,
                                    successes=sum(map(feasible, group)), median_hpwl=round(hpwl, 3),
                                    median_overlap_pct=round(median(r['overlap'] for r in group), 9),
                                    worst_overlap_pct=round(max(r['overlap'] for r in group), 9),
                                    median_outside=median(r['outside'] for r in group),
                                    paper_hpwl=PAPER[name], difference_pct=round(100*(hpwl/PAPER[name]-1), 2)))
    write_rows(out / 'summary.csv', summary)
    write_rows(out / 'runs.csv', runs)
    return summary


def layouts(data, out, phase, names, cases):
    fig, grid = plt.subplots(len(names), len(cases)+1, figsize=(3.6*(len(cases)+1), 3.8*len(names)),
                             squeeze=False, layout='constrained')
    for axes, name in zip(grid, names):
        d = design(data, name)
        for ax, case in zip(axes, ['start'] + cases):
            if case == 'start':
                z = initial(d)[0]
            else:
                saved = json.loads((out / phase / f'{name}-{case}.json').read_text())
                z = torch.tensor(saved['100'])
            hpwl, area, outside = d.measure(z[None])
            for centre, size in zip(z, d.size):
                ax.add_patch(Rectangle((centre - size/2).tolist(), *size.tolist(),
                                       facecolor='#3884b444', edgecolor='#195173', lw=.8))
            ax.scatter(*d.terminals.T, s=2, color='#ad550c', clip_on=False)
            label = {'control': 'continuation', 'noise': 'continuation + noise',
                     'fixed10000': 'fixed 10,000'}.get(case, case)
            ax.set_title(f'{name} · {label}\n{hpwl.item():,.0f} HPWL | {100*area.item()/d.area.item():.4g}% overlap', fontsize=10)
            ax.set(xlim=(0, 800), ylim=(0, 800), xticks=[0, 400, 800], yticks=[0, 400, 800], aspect='equal')
    fig.suptitle('GSRC HARD · seed 67 · equal scale · before legalisation', fontsize=14)
    fig.savefig(out / f'{phase}-layouts.png', dpi=160)
    plt.close(fig)


def trajectories(out):
    fig, axes = plt.subplots(2, 4, figsize=(17, 7), layout='constrained')
    for name, row in zip(DEV, axes):
        for case in ('signed', 'absolute', 'fixed10000', 'continuation'):
            history = read(out / 'pair' / f'{name}-{case}.csv')
            steps = [history[k:k+len(SEEDS)] for k in range(0, len(history), len(SEEDS))]
            for ax, key in zip(row, ('hpwl', 'overlap', 'median_gamma', 'penalty_norm')):
                values = [median([s[key] for s in group if s[key] != ''] or [math.nan]) for group in steps]
                ax.plot(range(1, 101), values, color=COLOURS[case], label=case, lw=1.6)
        row[0].axhline(PAPER[name], ls=':', c='#333333', label='paper Table 2')
        row[1].axhline(2, ls=':', c='#333333')
        row[1].set_yscale('symlog', linthresh=1)
        for ax, title in zip(row, ('HPWL', 'Pair area (%)', 'Weight on overlaps', 'Penalty gradient norm')):
            ax.set(title=f'{name} · {title}', xlabel='Outer step')
            ax.grid(alpha=.22)
    axes[0, 0].legend(fontsize=8)
    fig.suptitle('Deterministic pair rules · five-start medians · dotted lines: paper HPWL and 2% overlap')
    fig.savefig(out / 'trajectories.png', dpi=160)
    plt.close(fig)


if __name__ == '__main__':
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument('data', type=Path)
    args.add_argument('out', type=Path)
    opts = args.parse_args()
    torch.set_default_dtype(torch.float64)
    torch.set_num_threads(1)
    summary = summarise(opts.data, opts.out)
    layouts(opts.data, opts.out, 'pair', DEV, ['signed', 'absolute', 'fixed10000', 'continuation'])
    layouts(opts.data, opts.out, 'validate', HOLDOUT, ['fixed10000', 'control', 'noise'])
    trajectories(opts.out)
    print(f'Checked {len(summary)} cases across {len(SEEDS)} seeds.')
