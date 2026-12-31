#include "database/module_registry.h"
#include "rbsm/density_field.hpp"
#include "rbsm/solver.hpp"
#include "rbsm/spatial_index.hpp"

#include "odb/db.h"
#include "placement_row.h"
#include "utl/Logger.h"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
void require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}
} // namespace

int main() {
  utl::Logger logger;
  std::unique_ptr<odb::dbDatabase, decltype(&odb::dbDatabase::destroy)> db(
      odb::dbDatabase::create(), &odb::dbDatabase::destroy);
  db->setLogger(&logger);
  auto *tech = odb::dbTech::create(db.get(), "tech");
  auto *layer =
      odb::dbTechLayer::create(tech, "M1", odb::dbTechLayerType::ROUTING);
  auto *lib = odb::dbLib::create(db.get(), "lib", tech);
  auto *block =
      odb::dbBlock::create(odb::dbChip::create(db.get(), tech), "top");
  add_placement_row(block, lib);
  block->setCoreArea(odb::Rect(100, 200, 1100, 210));
  auto *master = odb::dbMaster::create(lib, "cell");
  master->setWidth(10);
  master->setHeight(6);
  master->setType(odb::dbMasterType::CORE);
  for (auto *name : {"A", "B"}) {
    auto *term = odb::dbMTerm::create(master, name, odb::dbIoType::INPUT,
                                      odb::dbSigType::SIGNAL);
    odb::dbBox::create(odb::dbMPin::create(term), layer, 1, 1, 3, 3);
  }
  master->setFrozen();
  for (auto *name : {"clk_i", "rst_i"})
    odb::dbNet::create(block, name);
  for (auto type : {odb::dbSigType::POWER, odb::dbSigType::GROUND,
                    odb::dbSigType::CLOCK, odb::dbSigType::RESET}) {
    auto *excluded =
        odb::dbNet::create(block, odb::dbSigType(type).getString());
    excluded->setSigType(type);
  }
  auto *net = odb::dbNet::create(block, "signal");
  net->setWeight(3);
  auto *a = odb::dbInst::create(block, master, "a");
  auto *b = odb::dbInst::create(block, master, "b");
  auto *c = odb::dbInst::create(block, master, "c");
  for (auto *inst : {a, b, c}) {
    inst->setPlacementStatus(odb::dbPlacementStatus::PLACED);
    inst->findITerm("A")->connect(net);
  }
  a->findITerm("B")->connect(net);
  b->setOrient(odb::dbOrientType::R90);
  database::ModuleRegistry registry;
  registry.collect(block, database::IoMode::SKIP);
  require(registry.nets().size() == 1 && registry.net(0).weight() == 3,
          "net selection or weight changed");
  const auto ma = registry.from_inst(a)->get_id();
  const auto mb = registry.from_inst(b)->get_id();
  const auto mc = registry.from_inst(c)->get_id();
  require(registry.at(mb)->get_width() == 6 &&
              registry.at(mb)->get_height() == 10,
          "expected oriented dimensions");
  b->setOrient(odb::dbOrientType::R0);
  require(registry.at(mb)->get_width() == 6, "geometry was not cached");
  rbsm::Solver solver(registry);
  solver.random_initialise();
  const auto start = registry.at(ma)->get_xy();
  require(start != registry.at(mc)->get_xy(), "random generator restarted per module");
  const auto core = registry.core();
  for (const auto &module : registry.movable_modules()) {
    const auto box = module.get_bbox().value();
    require(box.xmin >= core.xmin && box.xmax <= core.xmax &&
                box.ymin >= core.ymin && box.ymax <= core.ymax,
            "initial footprint outside core");
  }
  solver.random_initialise(68);
  require(start != registry.at(ma)->get_xy(), "trial seed was ignored");
  solver.random_initialise(67);
  require(start == registry.at(ma)->get_xy(), "default start is not seed 67");

  // Three equal-area cells, a shifted core and two bins. The cell straddling
  // the dividing line must split its contribution evenly between them.
  registry.place_module(ma, 300, 205);
  registry.place_module(mb, 600, 205);
  registry.place_module(mc, 900, 205);
  rbsm::DensityField spread(registry, 500);
  spread.update(registry);
  require(std::abs(spread.gradient(600, 205).first) < 1e-12,
          "uniform density generated a force");
  registry.place_module(mc, 350, 205);
  spread.update(registry);
  const auto [gx, gy] = spread.gradient(300, 205);
  require(gx < 0 && gy == 0 && spread.gradient(100, 205).first == 0 &&
              spread.gradient(1100, 205).first == 0,
          "density descent must push right with zero flux at walls");
  registry.place_module(mc, 900, 205);
  registry.place_module(ma, 850, 205);
  spread.update(registry);
  require(std::abs(spread.gradient(900, 205).first + gx) < 1e-12,
          "mirroring the excess must reverse the density force");

  // The field uses all three centres even when only A is active.
  registry.place_module(ma, 200, 205);
  registry.place_module(mb, 220, 205);
  registry.place_module(mc, 240, 205);
  rbsm::NetBatch active;
  active.active.resize(3);
  active.active[ma] = true;
  rbsm::Solver::PassResult field{0, std::vector<double>(3), std::vector<double>(3)};
  auto full_field = field;
  solver.add_mean_field(full_field);
  require(full_field.dx[ma] == -200 && full_field.dx[mb] == 0 &&
              full_field.dx[mc] == 200,
          "full-batch mean field must include every movable");
  solver.add_mean_field(field, &active);
  require(field.val == 4000 && field.dx[ma] == -200 && field.dy[ma] == 0 &&
              field.dx[mb] == 0 && field.dx[mc] == 0,
          "mean field must pull active modules towards the global mean");
  require(solver.converged(40.001, 40) && !solver.converged(41, 40) &&
              solver.converged(0, 0) && !solver.converged(1, 0),
          "incorrect relative HPWL stopping test");
  // Total area is 180, so intersections of 3 and 4.5 straddle the 2% limit.
  registry.place_module(mc, 209.5, 205);
  require(solver.converged(20, 20), "small residual overlap should be allowed");
  registry.place_module(mc, 209.25, 205);
  require(!solver.converged(20, 20), "stable HPWL cannot override overlap");

  // A 3-4 gradient gives unit noise scale at k=1, and 1/8 at k=2.
  field.dx[ma] = 3;
  field.dy[ma] = 4;
  field.dx[mc] = 100; // inactive: excluded from the norm and perturbation
  std::mt19937 noise_rng(69), oracle(69);
  std::normal_distribution<double> normal;
  const double nx = normal(oracle), ny = normal(oracle);
  auto second_step = field;
  solver.perturb(field, active, 1, noise_rng);
  noise_rng.seed(69);
  solver.perturb(second_step, active, 2, noise_rng);
  require(field.dx[ma] == 3 + nx && field.dy[ma] == 4 + ny &&
              field.dx[mc] == 100 && second_step.dx[ma] == 3 + nx / 8 &&
              second_step.dy[ma] == 4 + ny / 8,
          "incorrect Gaussian perturbation scale or batch scope");

  std::mt19937 sampling_rng(68);
  const auto noise_before = noise_rng;
  solver.pass(0.1, std::nullopt, sampling_rng, noise_rng, 0, solver.hpwl_subpass());
  require(sampling_rng == std::mt19937(68) && noise_rng == noise_before,
          "full-batch updates must not sample nets or add Gaussian noise");

  // A and C have feasible centres [105,1095] x [203,207]. B fits exactly in y.
  registry.place_module(ma, 103, 205);
  registry.place_module(mb, 500, 205);
  registry.place_module(mc, 600, 210);
  auto slopes = solver.hpwl_subpass();
  slopes.dx[ma] = -1.25;
  slopes.dy[mc] = 2.5;
  const auto gamma = solver.boundary_gamma(slopes);
  require(gamma[ma] == 2 && gamma[mb] == 1000 && gamma[mc] == 3,
          "boundary gamma must use the active axis and round up");
#ifdef RBSM_PAPER
  slopes.dx[ma] = 1.25;
  require(solver.boundary_gamma(slopes)[ma] == -1,
          "Eq. (15) must round the signed ratio -1.25 towards positive infinity");
#endif
  const auto boundary = solver.boundary_subpass(gamma);
  require(boundary.val == 13 && boundary.dx[ma] == -2 && boundary.dy[ma] == 0 &&
              boundary.dx[mc] == 0 && boundary.dy[mc] == 3 &&
              boundary.dx[mb] == 0 && boundary.dy[mb] == 0,
          "weighted boundary loss or inward descent direction is wrong");

  // Move to contact and beyond the opposite corner without refreshing gamma.
  registry.place_module(ma, 105, 207);
  registry.place_module(mc, 1096, 201);
  const auto moved_boundary = solver.boundary_subpass(gamma);
  require(moved_boundary.val == 9 && moved_boundary.dx[ma] == -1 &&
              moved_boundary.dy[ma] == 1 && moved_boundary.dx[mc] == 3 &&
              moved_boundary.dy[mc] == -3,
          "boundary slopes must change while weights remain frozen");
  require(solver.boundary_gamma(solver.hpwl_subpass())[ma] == 1000,
          "contact admits zero even when the chosen slope is nonzero");

  // A/B have half-sums (8, 8). Start with an x overlap and change the
  // active axis without changing the pair coefficient until the next pass.
  registry.place_module(ma, 200, 205);
  registry.place_module(mb, 204, 205);
  registry.place_module(mc, 600, 205);
  // Match each endpoint's derivative sign regardless of registry ID order.
  slopes.dx[ma] = 2;
  slopes.dx[mb] = -2;
  slopes.dy[ma] = slopes.dy[mb] = 0;
  const auto pairs = solver.overlap_gamma(slopes);
#ifdef RBSM_PAPER
  slopes.dx[ma] = -2;
  slopes.dx[mb] = 2;
  const auto negative = solver.overlap_subpass(solver.overlap_gamma(slopes));
  require(negative.val == -8 && negative.dx[ma] == -2 && negative.dx[mb] == 2,
          "Eq. (16) must preserve a negative weight on the active axis");
#endif
  const auto horizontal = solver.overlap_subpass(pairs);
  require(pairs.size() == 1 && horizontal.val == 8 &&
              horizontal.dx[ma] == 2 && horizontal.dx[mb] == -2,
          "incorrect pair weight or force direction");
  registry.place_module(ma, 204, 203);
  const auto vertical = solver.overlap_subpass(pairs);
  require(vertical.val == 12 && vertical.dx[ma] == 0 &&
              vertical.dy[ma] == 2 && vertical.dy[mb] == -2,
          "pair weight changed with the active axis");
  const auto refreshed = solver.overlap_gamma(slopes);
  require(refreshed.size() == 1 && solver.overlap_subpass(refreshed).val == 0,
          "explicit zero pair weight was replaced by the default");
  registry.place_module(ma, 200, 205);
  registry.place_module(mb, 600, 205);
  registry.place_module(mc, 205, 205);
  const auto trial_pair = solver.overlap_subpass(pairs, nullptr, 200000);
  require(trial_pair.val == 100000 && trial_pair.dx[ma] == 20000 &&
              trial_pair.dx[mc] == -20000,
          "trial weight must scale both the pair loss and its derivatives");
  const auto new_pair = solver.overlap_subpass(pairs);
  require(new_pair.val == 500 && new_pair.dx[ma] == 100 &&
              new_pair.dx[mc] == -100 && new_pair.dx[mb] == 0,
          "new overlaps must use gamma_0 and separated pairs must disappear");

  registry.place_module(ma, 0, 0);
  registry.place_module(mb, 0, 3);
  registry.place_module(mc, 10, 3);
  const auto hpwl = solver.hpwl_subpass();
  require(hpwl.val == 13 && hpwl.dx[ma] == -0.5 && hpwl.dx[mb] == -0.5 &&
              hpwl.dx[mc] == 1 && hpwl.dy[ma] == -1 && hpwl.dy[mb] == 0.5 &&
              hpwl.dy[mc] == 0.5,
          "RBSM must count distinct owners, not pins");
  rbsm::SpatialIndex index(registry);
  index.build();
  const auto hits = index.overlaps(mb);
  require(std::ranges::find(hits, ma) != hits.end(),
          "missing physical neighbour");
  registry.place_module(ma, -30, 0);
  index.build();
  const auto moved = index.overlaps(mb);
  require(std::ranges::find(moved, ma) == moved.end() &&
              solver.hpwl_subpass().val == 43,
          "movement not reflected in registry views");

  // Count terminals before deduplication: 500 two-pin owners meet the cap.
  auto *large = odb::dbNet::create(block, "large");
  for (int i = 0; i < 500; ++i) {
    const auto name = "u" + std::to_string(i);
    auto *inst = odb::dbInst::create(block, master, name.c_str());
    for (auto *term : inst->getITerms())
      term->connect(large);
  }
  registry.collect(block, database::IoMode::SKIP);
  require(registry.nets().size() == 2,
          "excluded a net with exactly 1000 ITerms");
  c->findITerm("B")->connect(large);
  registry.collect(block, database::IoMode::SKIP);
  require(registry.nets().size() == 1 && registry.net(0).weight() == 3,
          "included a net with more than 1000 ITerms");

  // Two nets share both B and C; the large net is isolated again.
  c->findITerm("B")->disconnect();
  auto *second = odb::dbNet::create(block, "second");
  b->findITerm("B")->connect(second);
  c->findITerm("B")->connect(second);
  auto *fixed = odb::dbInst::create(block, master, "obstacle");
  fixed->setLocation(195, 202);
  fixed->setPlacementStatus(odb::dbPlacementStatus::LOCKED);
  registry.collect(block, database::IoMode::SKIP);
  const auto degrees = rbsm::net_degrees(registry);
  require(degrees.size() == 3, "unexpected sampler fixture");
  for (const auto &n : registry.nets()) {
    require(degrees[n.id()] == (n.modules().size() == 500 ? 0u : 1u),
            "degree must count neighbouring nets only once");
  }
  rbsm::NetSampler sampler(registry);
  std::mt19937 rng(68), repeat(68);
  rbsm::NetBatch selected;
  int isolated = 0;
  for (int k = 0; k < 2000; ++k) {
    auto batch = sampler.draw(rng);
    require(batch.nets.size() == 1 && batch.nets == sampler.draw(repeat).nets,
            "unexpected batch size or non-reproducible draw");
    const auto id = batch.nets.front();
    isolated += degrees[id] == 0;
    if (registry.net(id).modules().size() == 2) selected = batch;
  }
  // P(isolated) = 1 / (1 + 2e) at T = 1.
  require(isolated > 220 && isolated < 410 && !selected.nets.empty(),
          "sampling does not reflect the degree softmax");
  const auto ia = registry.from_inst(a)->get_id();
  const auto ib = registry.from_inst(b)->get_id();
  const auto ic = registry.from_inst(c)->get_id();
  require(!selected.active[ia] && selected.active[ib] && selected.active[ic],
          "incorrect batch membership");
  registry.place_module(ia, 207, 205);
  // Recollection picked up B's restored R0 orientation (width 10).
  registry.place_module(ib, 205, 205);
  registry.place_module(ic, 300, 205);
  rbsm::Solver sampled(registry);
  const auto wire = sampled.hpwl_subpass(&selected);
  require(wire.val == 95 && wire.dx[ia] == 0 && wire.dx[ib] == -1,
          "batch HPWL included another net");
  const auto pair = sampled.overlap_subpass({}, &selected);
  require(pair.val == 500 && pair.dx[ib] == -100 && pair.dx[ia] == 0,
          "batch must exclude inactive movables but retain fixed obstacles");
  registry.place_module(ia, 0, 0);
  const auto limits = sampled.boundary_subpass(sampled.boundary_gamma(wire), &selected);
  require(limits.val == 0 && limits.dx[ia] == 0,
          "inactive module contributed a boundary penalty");

  // The other 500 unplaced cells are outside this core. Equal movable areas
  // should still move away from the fixed obstacle occupying the left bin.
  registry.place_module(ia, 300, 205);
  registry.place_module(ib, 600, 205);
  registry.place_module(ic, 900, 205);
  rbsm::DensityField blocked(registry, 500);
  blocked.update(registry);
  require(blocked.gradient(300, 205).first < 0,
          "fixed footprint did not reduce available bin area");
}
