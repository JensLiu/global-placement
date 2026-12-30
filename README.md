# Global placement

Places the cells of a chip design, so that the wires between them are short.
The input is an OpenDB file (`.odb`), and two algorithms are available:

- **GORDIAN** (the default)
- **Min-cut**, after Breuer

The results can be compared with OpenROAD's own placer.

## Quick start

Once everything is [set up](#setup), place a small design with both algorithms:

```sh
make full gcd                       # GORDIAN
make bench gcd ALGORITHM=mincut     # min-cut
```

Both print a table and the name of the folder with the pictures. Open
`bench/compare_layout.png` in that folder first.

`make designs` lists the designs you can use instead of `gcd`, and `make help`
lists all commands and settings.

## Setup

These steps are for Ubuntu. OpenROAD and Yosys take a long time to build, but
only have to be built once.

**1. Tools.** `make`, CMake 3.24 or newer, Ninja, a C++20 compiler with OpenMP,
Python 3 with Matplotlib, and [Bazelisk](https://bazel.build/install/bazelisk):

```sh
sudo apt install make cmake ninja-build g++ python3-matplotlib
```

The interactive viewer needs Matplotlib 3.9 or newer. Ubuntu 24.04 has an older
one: there, install it in a virtual environment with `pip install matplotlib`,
and activate that before using `make`.

**2. The repository with its submodules:**

```sh
git clone git@github.com:JensLiu/global-placement.git
cd global-placement
git submodule update --init --recursive
```

**3. OpenROAD.** This installs it in `install/OpenROAD/bin/`, where `make` finds
it. It also downloads the libraries this project is built with:

```sh
cd OpenROAD
bazelisk run --//:platform=gui //:install
cd ..
```

An `openroad` from another place also works: put it in your `PATH`, or set
`OPENROAD=path`. The `OpenROAD` folder must still be built once for the libraries.

**4. Yosys,** which turns the source code of a design into cells. `setup.sh`
installs the tools it needs:

```sh
cd OpenROAD-flow-scripts
sudo ./setup.sh
./build_openroad.sh --local --skip_openroad
cd ..
```

**5. The designs.** The placer starts from the file `3_2_place_iop.odb`: the
cells, the chip area, the macros and the pins are known, but the cells are not
placed yet. OpenROAD-flow-scripts creates it:

```sh
make -C OpenROAD-flow-scripts/flow \
  DESIGN_CONFIG=./designs/nangate45/gcd/config.mk \
  OPENROAD_EXE="$PWD/install/OpenROAD/bin/openroad" \
  results/nangate45/gcd/base/3_2_place_iop.odb
```

For another design, change `gcd` in both places. Only `bp` has a different name
in the first one:

| Design | `DESIGN_CONFIG` | Cells to place |
|---|---|---|
| `gcd` | `./designs/nangate45/gcd/config.mk` | 513 |
| `picorv32` | `./designs/nangate45/picorv32/config.mk` | 15,917 |
| `bp` | `./designs/nangate45/black_parrot/config.mk` | 212,263 |
| `ariane136` | `./designs/nangate45/ariane136/config.mk` | 163,835 |

`gcd` takes seconds; `bp` and `ariane136` take much longer.

**6. This project:**

```sh
make
```

## Running a design

| Command | What it does |
|---|---|
| `make run gcd` | Places the design. With GORDIAN, also draws every step |
| `make bench gcd` | Places it, legalises it with OpenROAD and compares the result |
| `make full gcd` | Both in one folder |

Add `ALGORITHM=mincut` for min-cut.

### Results

Every run gets a new folder in `build/traces/`:

| File | Contents |
|---|---|
| `images/` | One picture per step (GORDIAN, `run` and `full`) |
| `metrics.png` | How the wire length and other values change per step (GORDIAN) |
| `global_placement.odb` | The placement (`bench` and `full`) |
| `bench/compare_layout.png` | Picture of the placement, next to OpenROAD's |
| `bench/compare_metrics.png` | Wire length and congestion |

In the table, `legal HPWL` is the wire length after legalisation, and `x GPL` is
the ratio to OpenROAD: 1.0 is equal, and lower is better.

### Watching GORDIAN work

`images/` shows how the cells spread out from step to step. To go through the
steps interactively, with the left and right arrow keys:

```sh
python3 scripts/view_placement_trace.py build/traces/<folder> --bbox
```

Min-cut doesn't record its steps, so only its final placement can be shown.

### Without make

```sh
build/Release/odb_hello design.odb --algorithm mincut --write-db placed.odb
```

The input file is never changed, and an existing output file is never
overwritten.

## GORDIAN

GORDIAN treats every wire as a spring and looks for the positions with the
lowest total energy.

1. Solve for all cells at once. The fixed pins and macros pull the cells apart,
   but most of them still end up close together.
2. Divide each region in two, vertically and horizontally in turn. The cells are
   sorted by position and divided so that both halves get about the same cell
   area.
3. Solve again, with one extra rule: the centre of gravity of the cells in each
   region must be the centre of its free area.
4. Repeat until no region has more than 5 cells, or after 20 rounds.

The code is in `src/gordian/`; start with `solver.hpp`. It uses all processor
cores; set `OMP_NUM_THREADS` to use fewer.

| Setting | Value | Meaning |
|---|---|---|
| `IO_MODE` | `fixed` (default) | The pins of the chip pull on the cells |
| | `skip` | Ignore the pins, for designs where they have no position yet |

## Min-cut

Min-cut divides the cells so that as few nets as possible cross each cut.

1. The chip is divided into slots, and every cell needs one slot.
2. A block is cut in two, and its cells are divided over the halves. Cells and
   pins outside the block are taken into account.
3. This repeats until every cell has its own slot. After each round, the cuts
   are improved again with the new positions.

Cells count as one slot each, whatever their width. The code is in
`src/mincut/`; start with `solver.hpp`.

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

## Comparison

Wire length after legalisation, in µm, and the time to place the design:

| | gcd | picorv32 | bp |
|---|---|---|---|
| OpenROAD | 3,185 | 243,821 | 6.34 million |
| GORDIAN | 4,424 | 504,368 (2.9 s) | 15.38 million (217 s) |
| `mincut`, `fm` | 4,791 | 439,196 (3 s) | 15.71 million (64 s) |
| `mincut`, `kl` | 4,765 | 438,516 (52 s) | 15.66 million (104 min) |
| `mincut-slice`, `fm` | 5,433 | 699,147 (2.4 s) | 29.50 million (101 s) |
| `mincut-slice`, `kl` | 5,521 | 698,274 (17 s) | 29.11 million (76 min) |

## Tests

```sh
cmake --build build/Release
ctest --test-dir build/Release
```

GitHub runs these tests in Release and Debug, and the Python tests, on every
push (`.github/workflows/tests.yml`). They need neither OpenROAD nor the
designs. To build without them, for example only to run the tests, download the
libraries instead of doing steps 3 to 5:

```sh
scripts/fetch_dependencies.sh build/libraries
make GP_DEPENDENCY_CACHE="$PWD/build/libraries"
```

## Code

| Folder | Contents |
|---|---|
| `src/gordian/` | GORDIAN |
| `src/mincut/` | Min-cut |
| `src/database/` | Shared by both: reading the design, the chip area and its macros |
| `src/tracer/` | Records GORDIAN's steps |
| `src/libs/` | OpenDB, copied from OpenROAD |
| `scripts/` | Pictures and the comparison with OpenROAD |
