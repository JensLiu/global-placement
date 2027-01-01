"""Independent checks of the controlled GSRC loop. Run with CPU PyTorch."""
from pathlib import Path
import sys

import torch

from gsrc_loop import SEEDS, Case, design, grad, initial, pair_weights, penalty, run_job, toy


def check(data, out):
    torch.set_num_threads(1)
    torch.set_default_dtype(torch.float64)
    distances = {(r['blocks'], r['first'], r['rule']): r['final'] for r in toy()}
    for first in ('A', 'B'):
        for rule, expected in [('signed', 49.6), ('absolute', 50.), ('double', 50.2)]:
            assert abs(distances[2, first, rule] - expected) < 1e-10
    assert distances[3, 'A', 'absolute'] > 50 > distances[3, 'B', 'absolute']
    h = torch.tensor([[2., 0.]])
    s = torch.tensor([[1. / 100, 0.]])
    prev = torch.tensor([1000.])
    for _ in range(20):
        new = pair_weights('continuation', h, -h, s, prev)
        assert (new >= prev).all() and (new <= 10000).all()
        assert torch.equal(new, pair_weights('continuation', h, -h, s * 0, new))
        prev = new
    assert new.item() == 10000
    for name in ('n10', 'n30'):
        d = design(data, name)
        z = initial(d).requires_grad_()
        active = torch.ones(z.shape[:2], dtype=torch.bool)
        active[1, 1::2] = False
        active[2] = False
        # Place one cell outside to exercise both terms, including inactive masks.
        with torch.no_grad():
            z[:, 1, 0] = -1
        weights = torch.linspace(-100, 1000, len(d.i)).expand(len(SEEDS), -1)
        actual = penalty(d, z, active, weights)
        both = active[:, d.i] & active[:, d.j]
        expected = (d.hat(z[:, d.i] - z[:, d.j]) * weights * both).sum()
        expected += 1000 * (d.boundary(z) * active).sum()
        torch.testing.assert_close(actual, expected)
        by_pair = grad(actual, z)
        torch.testing.assert_close(by_pair, grad(expected, z))
        assert torch.count_nonzero(by_pair[~active]).item() == 0
    out.mkdir(exist_ok=True, parents=True)
    job = (data, out, 'n10', Case('check', 'continuation', sampling='T10', noise=True), 3)
    a = run_job(job)
    assert a == run_job(job)
    print('Passed toy, continuation, dense-gradient, inactive-owner and replay checks.')


if __name__ == '__main__':
    check(Path(sys.argv[1]), Path(sys.argv[2]))
