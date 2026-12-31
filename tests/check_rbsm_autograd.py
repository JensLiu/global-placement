"""Optional CPU PyTorch oracle for the C++ rbsm_gradients JSON dump.

Uses independent all-pairs enumeration. No PyTorch dependency in the placer.
"""
import json
import sys
from pathlib import Path

import torch


def audit(data):
    torch.set_num_threads(1)
    torch.set_default_dtype(torch.float64)
    n = data['movable']
    physical = torch.tensor(data['physical'])
    size = torch.tensor(data['sizes'])
    core = torch.tensor(data['core'])
    nets = [torch.tensor(ids) for ids in data['nets']]
    i, j = physical[torch.triu_indices(len(physical), len(physical), 1)]
    movable = i < n  # registry IDs put all movables before fixed cells
    i, j = i[movable], j[movable]
    radius = (size[i] + size[j]) / 2
    zero = torch.tensor(0.)
    print(f'PyTorch {torch.__version__}, {n} movables, {len(nets)} nets, {len(i)} pairs')
    for state in data['states']:
        z = torch.tensor(state['xy'], requires_grad=True)
        wire = sum((z[ids].amax(0) - z[ids].amin(0)).sum() for ids in nets)
        field = 5 * (z[physical] - z[physical].mean(0)).square().sum()
        edges = torch.cat((core[:2] + size[:n] / 2 - z[:n],
                           z[:n] + size[:n] / 2 - core[2:]))
        offset = (z[i] - z[j]).abs() / radius
        hat = 1 - torch.maximum(offset[:, 0], offset[:, 1])

        def grad(loss):
            return torch.autograd.grad(loss, z, retain_graph=True)[0][:n]

        def compare(key, loss):
            ref = state[key]
            manual = torch.tensor([ref['dx'], ref['dy']]).T
            actual = grad(loss)
            torch.testing.assert_close(loss.detach(), torch.tensor(ref['value']),
                                       rtol=1e-10, atol=1e-9)
            torch.testing.assert_close(actual, manual, rtol=1e-10, atol=1e-8)
            print(f'  {key}: max |gradient difference| {(actual-manual).abs().max():.3g}')
            return actual

        print(state['name'])
        h = compare('wire', wire)
        m = compare('mean', field)
        # maximum(t, 0) splits equality, matching the C++ half-slopes.
        b = compare('boundary', torch.maximum(edges, zero).sum())
        p = compare('pair', torch.maximum(hat, zero).sum())
        for name, a, other in [('boundary', b, grad(edges.relu().sum())),
                               ('pair', p, grad(hat.relu().sum()))]:
            changed = ((a - other).abs() > 1e-12).any(1).sum().item()
            print(f'  ReLU instead of maximum: {changed} changed {name} gradients')
        indexed = sum((z[ids].max(0).values - z[ids].min(0).values).sum() for ids in nets)
        changed = ((grad(indexed) - h).abs() > 1e-12).any(1).sum().item()
        print(f'  indexed max/min: {changed} changed wire gradients')
        if state['name'] == 'random':
            next_cpp = next(s for s in data['states'] if s['name'] == 'after_wire_and_mean')
            torch.testing.assert_close(z[:n] - 0.1 * (h + m), torch.tensor(next_cpp['xy'])[:n],
                                       atol=1e-8, rtol=0)
            for label, g in [('HPWL only', h), ('sum', h + m),
                             ('mean per block', h + m / len(physical))]:
                moved = z[:n] - 0.1 * g
                span = (moved.amax(0) - moved.amin(0)).detach().tolist()
                print(f'  {label}: first-step span {span[0]:.3f} x {span[1]:.3f} DBU')


if __name__ == '__main__':
    audit(json.loads(Path(sys.argv[1]).read_text()))
