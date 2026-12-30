# Global placement

Places the cells of a chip design. The input is an OpenDB file (`.odb`) from
[OpenROAD-flow-scripts](https://github.com/The-OpenROAD-Project/OpenROAD-flow-scripts).
Two algorithms are available:

- **GORDIAN** (the default)
- **Min-cut**, after Breuer

`make help` lists all commands and settings.

## Using min-cut

Place a design, legalise it with OpenROAD and compare it with OpenROAD's own
placement:

```sh
make bench gcd ALGORITHM=mincut
```

`make designs` lists the available designs. This needs `openroad`: either in
`install/OpenROAD/bin/`, in your `PATH`, or given with `OPENROAD=path`.

To check only that the placement runs, without saving it:

```sh
make run gcd ALGORITHM=mincut
```

### Options

| Setting | Value | Meaning |
|---|---|---|
| `ALGORITHM` | `mincut` | Quadrature: cut vertically and horizontally in turn |
| | `mincut-slice` | Slice/bisection: cut off one row at a time, then divide the rows |
| `PARTITIONER` | `fm` (default) | Fiduccia-Mattheyses: moves one cell at a time, fast |
| | `kl` | Kernighan-Lin, as in the paper: swaps two cells, slow on large designs |

For example, slice/bisection with Kernighan-Lin:

```sh
make bench gcd ALGORITHM=mincut-slice PARTITIONER=kl
```

`mincut` with `fm` is the best choice: slice/bisection gives longer wires, and
`kl` gives nearly the same result as `fm` but takes much longer.

### Results

`make bench` prints a table and writes everything to a new folder,
`build/traces/<design>-<algorithm>-<partitioner>-<time>/`:

| File | Contents |
|---|---|
| `global_placement.odb` | The placement |
| `bench/compare_layout.png` | Picture of the placement, next to OpenROAD's |
| `bench/compare_metrics.png` | Wire length and congestion |

In the table, `legal HPWL` is the wire length after legalisation, and `x GPL` is
the ratio to OpenROAD: 1.0 is equal, and lower is better.

Min-cut doesn't record its steps, so there are no pictures of them as there are
for GORDIAN.

### Without make

```sh
make build
build/Release/odb_hello design.odb --algorithm mincut --partitioner fm --write-db placed.odb
```

The input file is never changed, and an existing output file is never
overwritten.

### Comparison

Wire length after legalisation, in µm, and the time to place the design:

| | gcd | picorv32 | bp |
|---|---|---|---|
| OpenROAD | 3,185 | 243,821 | 6.34 million |
| GORDIAN | 4,424 | 504,368 (2.9 s) | 15.38 million (217 s) |
| `mincut`, `fm` | 4,791 | 439,196 (3 s) | 15.71 million (64 s) |
| `mincut`, `kl` | 4,765 | 438,516 (52 s) | 15.66 million (104 min) |
| `mincut-slice`, `fm` | 5,433 | 699,147 (2.4 s) | 29.50 million (101 s) |
| `mincut-slice`, `kl` | 5,521 | 698,274 (17 s) | 29.11 million (76 min) |

### How it works

1. The chip is divided into slots, and every cell needs one slot.
2. A block is cut in two, and its cells are divided so that few nets cross the
   cut. Cells and pins outside the block are taken into account.
3. This repeats until every cell has its own slot. After each round, the cuts
   are improved again with the new positions.

Cells count as one slot each, whatever their width. The code is in
`src/mincut/`; `solver.hpp` is the place to start reading.

## Tests

```sh
cmake --build build/Release
ctest --test-dir build/Release
```
