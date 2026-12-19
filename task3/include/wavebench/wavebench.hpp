#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace wavebench {

class error : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class config_error : public error {
 public:
  using error::error;
};

class numerics_error : public error {
 public:
  numerics_error(std::size_t region, std::size_t step, std::size_t i, std::size_t j);

  [[nodiscard]] std::size_t region() const noexcept;
  [[nodiscard]] std::size_t step() const noexcept;
  [[nodiscard]] std::size_t i() const noexcept;
  [[nodiscard]] std::size_t j() const noexcept;

 private:
  std::size_t region_;
  std::size_t step_;
  std::size_t i_;
  std::size_t j_;
};

enum class boundary { fixed, reflective, periodic };

using field_fn = std::function<double(double x, double y)>;

struct config {
  std::size_t grid_w = 256;
  std::size_t grid_h = 256;
  double rho = 0.5;
  double gamma = 0.15;
  boundary edges = boundary::periodic;
  field_fn initial;
  field_fn initial_prev;

  std::size_t regions = 4;
  std::size_t threads = 0;

  bool early_stop = true;
  double eps_amp = 1e-9;

  std::size_t snapshot_period = 24;
  std::filesystem::path frame_dir;

  bool track_energy = false;

  std::function<void(std::vector<double>& next, std::size_t step, std::size_t region)> fault_hook;
  std::function<void(std::size_t step)> step_hook;
};

struct frame {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint32_t step = 0;
  std::vector<double> values;
};

[[nodiscard]] frame read_frame(const std::filesystem::path& file);

struct metrics {
  std::size_t steps = 0;
  std::size_t threads = 0;
  std::size_t regions = 0;
  std::vector<std::pair<std::size_t, double>> energy;
};

class bench {
 public:
  explicit bench(config cfg);
  ~bench();

  bench(const bench&) = delete;
  bench& operator=(const bench&) = delete;
  bench(bench&&) = delete;
  bench& operator=(bench&&) = delete;

  void run(std::size_t max_steps);
  void stop() noexcept;

  void snapshot(const std::filesystem::path& file) const;
  [[nodiscard]] const std::vector<double>& field() const;
  [[nodiscard]] std::size_t steps_done() const noexcept;
  [[nodiscard]] metrics stats() const;

 private:
  struct impl;
  std::unique_ptr<impl> impl_;
};

}  // namespace wavebench
