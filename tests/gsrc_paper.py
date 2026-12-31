"""Small, independent PyTorch experiments, not the authors' implementation.

Use the Michigan HARD n10/n30 triples and optional arXiv v2 vector panels.
See gsrc_paper.md for assumptions. No OpenDB or placement-solver imports.
"""
import argparse
import csv
import math
import re
from collections import defaultdict
from pathlib import Path

import torch

SIDE = 800
# Each row changes one or more explicit choices; all share starts and noise.
# (label, mean coefficient divisor, gamma rule, sampled, perturb)
CASES = [
    ('sum', 1, 'signed', True, True),
    ('per_block', None, 'signed', True, True),
    ('no_mean', math.inf, 'signed', True, True),
    ('no_mean_abs', math.inf, 'abs', True, True),
    ('no_mean_fixed', math.inf, 'fixed', True, True),
    ('no_mean_no_noise', math.inf, 'signed', True, False),
    ('no_mean_full', math.inf, 'signed', False, True),
    ('sum_full_quiet', 1, 'signed', False, False),
    ('scaled', SIDE, 'signed', True, True),
    ('scaled_abs', SIDE, 'abs', True, True),
    ('scaled_fixed', SIDE, 'fixed', True, True),
    ('sum_abs', 1, 'abs', True, True),
    ('sum_fixed', 1, 'fixed', True, True),
    ('per_block_fixed', None, 'fixed', True, True),
    ('no_mean_1000', math.inf, 'initial', True, True),
]


def panels(path, sizes):
    """Read rectangles as text, never execute PostScript. Check panel order."""
    lines = path.read_text(encoding='latin1').splitlines()
    boxes = defaultdict(list)
    for k, line in enumerate(lines):
        if line != '0.529 0.808 0.922 setrgbcolor':
            continue
        clip = lines[k - 7].split()
        assert clip[4] == 'rectclip'
        x0, y0, width, height = map(float, clip[:4])
        l, b = map(float, lines[k - 6].split()[:2])
        r, t = map(float, lines[k - 4].split()[:2])
        boxes[x0].append([((l + r) / 2 - x0) * SIDE / width,
                          ((b + t) / 2 - y0) * SIDE / height,
                          (r - l) * SIDE / width, (t - b) * SIDE / height])
    assert len(boxes) == 4
    for x in sorted(boxes):
        data = torch.tensor(boxes[x][:len(sizes)])
        torch.testing.assert_close(data[:, 2:], sizes, rtol=0, atol=0.002)
        yield data[:, :2]


class Design:
    def __init__(self, directory, name):
        self.name = name
        rows = [s.split() for s in (directory / f'{name}.blocks').read_text().splitlines()
                if 'hardrectilinear' in s]
        coords = {a: [float(b), float(c)] for a, b, c in
                  (s.split() for s in (directory / f'{name}.pl').read_text().splitlines()
                   if s.startswith(('sb', 'p')))}
        self.n = len(rows)
        self.size = torch.tensor([[float(x) for x in re.findall(r'\d+', ' '.join(r[3:]))[-4:-2]]
                                  for r in rows])
        names = [r[0] for r in rows] + [s for s in coords if s.startswith('p')]
        ids = {s: k for k, s in enumerate(names)}
        self.original = torch.tensor([coords[s] for s in names[:self.n]]) + self.size / 2
        self.terminals = torch.tensor([coords[s] for s in names[self.n:]])
        nets = []
        lines = iter((directory / f'{name}.nets').read_text().splitlines())
        for line in lines:
            if line.startswith('NetDegree'):
                nets.append([ids[next(lines).split()[0]] for _ in range(int(line.split()[-1]))])
        self.count = len(nets)
        self.pins = sum(map(len, nets))
        self.indices = torch.nn.utils.rnn.pad_sequence(
            [torch.tensor(net) for net in nets], batch_first=True, padding_value=-1)
        self.incidence = torch.zeros(self.count, self.n, dtype=torch.bool)
        for k, net in enumerate(nets):
            self.incidence[k, [i for i in net if i < self.n]] = True
        incidence = self.incidence.double()
        self.degree = (incidence @ incidence.T > 0).sum(1) - 1
        self.i, self.j = torch.triu_indices(self.n, self.n, 1)
        self.radius = (self.size[self.i] + self.size[self.j]) / 2
        self.area = self.size.prod(1).sum()
        hpwl, ov, _ = self.measure(self.original[None])
        # Table 2 prints whole units. Preserve the archive's half-unit centres.
        self.input_hpwl = hpwl.item()
        expected = {'n10': 64299, 'n30': 179811, 'n50': 234281.5,
                    'n100': 395719, 'n200': 738707, 'n300': 937608.5}
        assert self.input_hpwl == expected[name] and ov.item() == 0
        for ext, counts in [('blocks', {'NumHardRectilinearBlocks': self.n,
                                        'NumTerminals': len(self.terminals)}),
                            ('nets', {'NumNets': self.count, 'NumPins': self.pins})]:
            content = (directory / f'{name}.{ext}').read_text()
            for key, value in counts.items():
                assert int(re.search(rf'{key}\s*:\s*(\d+)', content)[1]) == value
        print(name, 'blocks, terminals, nets, pins, area:', self.n, len(self.terminals),
              self.count, self.pins, self.area.item(), 'baseline HPWL:', hpwl.item())
        self.panel = None
        eps = directory / f'{name}_placement_comparison.eps'
        if eps.exists():
            original, self.panel, _, _ = panels(eps, self.size)
            torch.testing.assert_close(original, self.original, atol=0.004, rtol=0)
            print('  vector panel (approximate HPWL, pair area, outside):',
                  [round(t.item(), 4) for t in self.measure(self.panel[None])])
            z = self.panel[None].requires_grad_()
            h = grad(self.lengths(z), z)
            m = grad(5 * (z - z.mean(1, keepdim=True)).square(), z)
            print('  full mean / HPWL gradient norm:', round(float(m.norm() / h.norm()), 1))

    def lengths(self, z):
        xy = torch.cat([z, self.terminals.expand(len(z), -1, -1)], dim=1)
        a = xy[:, self.indices]
        pad = (self.indices < 0).unsqueeze(-1)
        return (a.masked_fill(pad, -math.inf).amax(2) - a.masked_fill(pad, math.inf).amin(2)).sum(2)

    def boundary(self, z):
        return ((self.size / 2 - z).relu() + (z + self.size / 2 - SIDE).relu()).sum(2)

    def hat(self, delta):
        return (1 - (delta.abs() / self.radius).amax(2)).relu()

    def measure(self, z):
        a, b = z - self.size / 2, z + self.size / 2
        side = (torch.minimum(b[:, self.i], b[:, self.j]) -
                torch.maximum(a[:, self.i], a[:, self.j])).relu()
        return self.lengths(z).sum(1), side.prod(2).sum(1), (self.boundary(z) > 0).sum(1)


def grad(loss, z):
    return torch.autograd.grad(loss.sum(), z)[0]


def coefficients(d, z, absolute, fixed):
    # Differentiate with respect to each pair difference before accumulation.
    z = z.detach().requires_grad_()
    h = grad(d.lengths(z), z)
    b = grad(d.boundary(z), z)
    delta = (z[:, d.i] - z[:, d.j]).detach().requires_grad_()
    p = grad(d.hat(delta), delta)

    def weight(g, s):
        ratio = g / s.masked_fill(s == 0, 1)
        ratio = torch.where(absolute[:, None, None], ratio.abs(), ratio)
        w = ratio.masked_fill(s == 0, -math.inf).amax(2).ceil()
        adaptive = torch.where(s.any(2), w, 1000.)
        return torch.where(fixed[:, None] != 0, fixed[:, None], adaptive)

    return weight(h, b), weight(h[:, d.i], p)


def run(d, steps, seeds, temperature, writer):
    # Vectorise independent trials; never mix their means, norms or objectives.
    replicas = len(CASES)
    def column(index):
        return torch.tensor([case[index] for case in CASES] * seeds)
    absolute = torch.tensor([case[2] == 'abs' for case in CASES] * seeds)
    fixed = torch.tensor([{'fixed': 10000., 'initial': 1000.}.get(case[2], 0.)
                          for case in CASES] * seeds)
    sampled, noise = column(3), column(4)
    alpha = torch.tensor([5. / (case[1] or d.n) for case in CASES] * seeds)
    generators = [torch.Generator().manual_seed(67 + i) for i in range(seeds)]
    def draw(fn, shape):
        return torch.stack([fn(shape, generator=g) for g in generators]).repeat_interleave(replicas, 0)
    z = d.size / 2 + draw(torch.rand, (d.n, 2)) * (SIDE - d.size)
    snapshots = {'start': z.clone()}
    stopped = torch.zeros(len(z), dtype=torch.long)
    old_hpwl = d.lengths(z).sum(1)
    lr = 0.1
    incidence = d.incidence.double()
    for outer in range(steps):
        old = z.clone()
        gb, gp = coefficients(d, z, absolute, fixed)
        for inner in range(25):
            k = 25 * outer + inner + 1
            u = draw(torch.rand, (d.count,)).clamp_min(1e-15)
            logits = d.degree / temperature - (-u.log()).log()
            selected = logits.topk(math.ceil(d.count / 5), dim=1).indices
            batch = torch.zeros_like(logits, dtype=torch.bool).scatter_(1, selected, True)
            batch |= ~sampled[:, None]
            active = (batch.double() @ incidence) > 0
            active &= (stopped == 0)[:, None]

            def update(z, loss):
                g = grad(loss, z) * active[:, :, None]
                scale = (0.2 / k**3) * g.norm(dim=(1, 2)) * noise
                eta = draw(torch.randn, (d.n, 2)) * active[:, :, None]
                return z.detach() - lr * (g + scale[:, None, None] * eta)

            z.requires_grad_()
            mean = (z - z.mean(1, keepdim=True)).square().sum((1, 2))
            z = update(z, (d.lengths(z) * batch).sum(1) + alpha * mean)
            if k == 1:
                snapshots['wire'] = z.clone()
            z.requires_grad_()
            pairs = active[:, d.i] & active[:, d.j]
            penalty = (gb * d.boundary(z) * active).sum(1)
            penalty += (gp * d.hat(z[:, d.i] - z[:, d.j]) * pairs).sum(1)
            z = update(z, penalty)
            if k == 1:
                snapshots['split'] = z.clone()
        if outer == 0:
            snapshots['outer'] = z.clone()
        hpwl, overlap, _ = d.measure(z)
        done = ((old_hpwl / hpwl - 1).abs() < 1e-4) & (overlap < 0.02 * d.area) & (stopped == 0)
        stopped[done] = outer + 1
        z[done] = old[done]  # Algorithm 3 line 20
        old_hpwl = hpwl
        lr = 0.1 * (1 + math.cos(math.pi * outer / steps)) / 2
    snapshots['final'] = z
    for stage, positions in snapshots.items():
        assert torch.isfinite(positions).all()
        hpwl, area, outside = d.measure(positions)
        span = positions.amax(1) - positions.amin(1)
        for i in range(len(z)):
            writer.writerow([d.name, 67 + i // replicas, CASES[i % replicas][0], stage,
                             float(hpwl[i]), float(area[i]), float(100 * area[i] / d.area),
                             int(outside[i]), *span[i].tolist(), int(stopped[i]) if stage == 'final' else ''])
    return snapshots


def plot(d, snapshots, directory):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib.patches import Rectangle
    fig, axes = plt.subplots(2, 4, figsize=(15, 8.5), layout='constrained')
    def pos(label, stage='final'):
        return snapshots[stage][[c[0] for c in CASES].index(label)]
    panels = [('GSRC input', d.original), ('Paper panel (approx.)', d.panel),
              ('Random start', pos('sum', 'start')), ('Sum, first wire step¹', pos('sum_full_quiet', 'wire')),
              ('Sum, signed γ', pos('sum')), ('Per block, signed γ', pos('per_block')),
              ('No mean, signed γ', pos('no_mean')), ('No mean, fixed γ', pos('no_mean_fixed'))]
    for ax, (title, xy) in zip(axes.flat, panels):
        if xy is None:
            ax.set_axis_off()
            continue
        hpwl, area, outside = d.measure(xy[None])
        for idx, (p, wh) in enumerate(zip(xy, d.size)):
            ax.add_patch(Rectangle((p - wh / 2).tolist(), *wh.tolist(),
                                   facecolor='#56b4e940', edgecolor='#145a87', linewidth=1.1))
            ax.text(*p.tolist(), str(idx), ha='center', va='center', fontsize=6, clip_on=True)
        ax.scatter(*d.terminals.T, s=4, color='#e17b19', clip_on=False)
        ax.set(xlim=(0, SIDE), ylim=(0, SIDE), aspect='equal', xticks=[0,400,800], yticks=[0,400,800])
        ax.set_title(f'{title}\nHPWL {hpwl.item():,.0f} • pair area {area.item():,.1f} • out {outside.item()}', fontsize=10)
    fig.suptitle(f'GSRC {d.name}  |  Matched start, seed 67  |  ¹Full batch, no noise. Bottom: sampled with noise, before legalisation.', fontsize=13)
    fig.savefig(directory / f'{d.name}-comparison.png', dpi=160)
    plt.close(fig)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('data', type=Path)
    parser.add_argument('--steps', type=int, default=100)
    parser.add_argument('--seeds', type=int, default=5)
    parser.add_argument('--temperature', type=float, default=1.0)
    args = parser.parse_args()
    if min(args.steps, args.seeds, args.temperature) <= 0 or not math.isfinite(args.temperature):
        parser.error('Expected positive steps, seed count and temperature')
    torch.set_num_threads(1)
    torch.set_default_dtype(torch.float64)
    with (args.data / 'trials.csv').open('w', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow('design seed case stage hpwl area percent outside span_x span_y stop'.split())
        for name in ('n10', 'n30'):
            design = Design(args.data, name)
            plot(design, run(design, args.steps, args.seeds, args.temperature, writer), args.data)
