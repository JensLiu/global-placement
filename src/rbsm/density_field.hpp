#pragma once

#include "database/module_registry.h"
#include <Eigen/Dense>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace rbsm {

// Coarse spreading for the projected trial only. The negative gradient of
// a Neumann Poisson potential moves cells from excess to spare capacity.
class DensityField {
  using Grid = Eigen::MatrixXd;
  using Box = database::ModuleBBox;

  static int bins(double length, double pitch) {
    if (!(length > 0 && pitch > 0 && std::isfinite(pitch)))
      throw std::invalid_argument("Invalid density grid dimensions");
    return static_cast<int>(std::clamp(std::round(length / pitch), 1.0, 128.0));
  }

  // Orthonormal eigenvectors of the cell-centred, no-flux Laplacian.
  static Grid basis(int n) {
    Grid q(n, n);
    for (int k = 0; k < n; ++k)
      for (int i = 0; i < n; ++i)
        q(i, k) = std::sqrt((k == 0 ? 1.0 : 2.0) / n) *
                  std::cos(std::numbers::pi * k * (i + 0.5) / n);
    return q;
  }

  // Deposit actual clipped footprint area, not cell-centre counts.
  void deposit(Grid &grid, const Box &box) const {
    const double l =
        std::clamp((box.xmin - core_.xmin) / dx_, 0.0, double(nx_));
    const double r =
        std::clamp((box.xmax - core_.xmin) / dx_, 0.0, double(nx_));
    const double b =
        std::clamp((box.ymin - core_.ymin) / dy_, 0.0, double(ny_));
    const double t =
        std::clamp((box.ymax - core_.ymin) / dy_, 0.0, double(ny_));
    for (int j = int(b); j < t; ++j)
      for (int i = int(l); i < r; ++i)
        grid(i, j) += (std::min(i + 1.0, r) - std::max(double(i), l)) *
                      (std::min(j + 1.0, t) - std::max(double(j), b));
  }

public:
  DensityField(const database::ModuleRegistry &registry, double pitch)
      : core_(registry.core()), nx_(bins(core_.xmax - core_.xmin, pitch)),
        ny_(bins(core_.ymax - core_.ymin, pitch)),
        dx_((core_.xmax - core_.xmin) / nx_),
        dy_((core_.ymax - core_.ymin) / ny_), qx_(basis(nx_)), qy_(basis(ny_)),
        inverse_(nx_, ny_), capacity_(Grid::Zero(nx_, ny_)),
        potential_(Grid::Zero(nx_, ny_)) {
    for (const auto &module : registry.fixed_modules()) {
      if (const auto box = module.get_bbox())
        deposit(capacity_, *box);
    }
    capacity_ = (1.0 - capacity_.array()).max(0.0);
    if (capacity_.sum() <= 0)
      throw std::runtime_error("No free density capacity");
    // Scale lengths by the geometric mean bin pitch. The constant mode
    // cannot move mass and must not be divided by zero.
    for (int j = 0; j < ny_; ++j) {
      for (int i = 0; i < nx_; ++i) {
        const double lambda =
            2 * (1 - std::cos(std::numbers::pi * i / nx_)) * dy_ / dx_ +
            2 * (1 - std::cos(std::numbers::pi * j / ny_)) * dx_ / dy_;
        inverse_(i, j) = (i == 0 && j == 0) ? 0 : 1 / lambda;
      }
    }
  }

  void update(const database::ModuleRegistry &registry) {
    Grid charge = Grid::Zero(nx_, ny_);
    for (const auto &module : registry.movable_modules())
      deposit(charge, module.get_bbox().value());
    const double target = charge.sum() / capacity_.sum();
    charge -= target * capacity_;
    Grid spectral = qx_.transpose() * charge * qy_;
    spectral.array() *= inverse_.array();
    potential_ = qx_ * spectral * qy_.transpose();
  }

  // Interpolate normal derivatives between opposite faces. At a wall the
  // missing neighbour equals the boundary bin, so the outward flux is zero.
  auto gradient(double x, double y) const -> std::pair<double, double> {
    const double u = std::clamp((x - core_.xmin) / dx_, 0.0, double(nx_));
    const double v = std::clamp((y - core_.ymin) / dy_, 0.0, double(ny_));
    const int i = std::min(int(u), nx_ - 1), j = std::min(int(v), ny_ - 1);
    const double p = potential_(i, j);
    const double gx =
        std::lerp(p - potential_(std::max(i - 1, 0), j),
                  potential_(std::min(i + 1, nx_ - 1), j) - p, u - i);
    const double gy =
        std::lerp(p - potential_(i, std::max(j - 1, 0)),
                  potential_(i, std::min(j + 1, ny_ - 1)) - p, v - j);
    return {gx * std::sqrt(dy_ / dx_), gy * std::sqrt(dx_ / dy_)};
  }

private:
  Box core_;
  int nx_, ny_;
  double dx_, dy_;
  Grid qx_, qy_, inverse_, capacity_, potential_;
};
} // namespace rbsm
