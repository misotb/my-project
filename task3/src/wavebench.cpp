#include "wavebench/wavebench.hpp"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>

namespace wavebench {
namespace {

constexpr std::uint32_t kVersion = 1;
constexpr char kMagic[4] = {'W', 'B', 'C', 'H'};

void write_u32(std::ostream& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.put(static_cast<char>((value >> shift) & 0xffu));
  }
}

std::uint32_t read_u32(std::istream& in) {
  std::uint32_t value = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    const int byte = in.get();
    if (byte == std::char_traits<char>::eof()) {
      throw error("truncated frame header");
    }
    value |= static_cast<std::uint32_t>(byte) << shift;
  }
  return value;
}

void write_double(std::ostream& out, double value) {
  std::uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  for (int shift = 0; shift < 64; shift += 8) {
    out.put(static_cast<char>((bits >> shift) & 0xffu));
  }
}

double read_double(std::istream& in) {
  std::uint64_t bits = 0;
  for (int shift = 0; shift < 64; shift += 8) {
    const int byte = in.get();
    if (byte == std::char_traits<char>::eof()) {
      throw error("truncated frame data");
    }
    bits |= static_cast<std::uint64_t>(byte) << shift;
  }
  double value = 0;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

void write_frame_file(const std::filesystem::path& file, std::uint32_t width, std::uint32_t height,
                      std::uint32_t step, const std::vector<double>& values) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  if (!out) {
    throw error("cannot open frame file: " + file.string());
  }
  out.write(kMagic, 4);
  write_u32(out, kVersion);
  write_u32(out, width);
  write_u32(out, height);
  write_u32(out, step);
  for (const double value : values) {
    write_double(out, value);
  }
  out.close();
  if (!out) {
    throw error("cannot write frame file: " + file.string());
  }
}

std::string padded_step(std::size_t step) {
  std::string text = std::to_string(step);
  while (text.size() < 4) {
    text.insert(text.begin(), '0');
  }
  return text;
}

}  // namespace

numerics_error::numerics_error(std::size_t region, std::size_t step, std::size_t i, std::size_t j)
    : error("numerical failure in region " + std::to_string(region) + " at step " +
            std::to_string(step) + ", node (" + std::to_string(i) + "," + std::to_string(j) + ")"),
      region_(region),
      step_(step),
      i_(i),
      j_(j) {}

std::size_t numerics_error::region() const noexcept { return region_; }
std::size_t numerics_error::step() const noexcept { return step_; }
std::size_t numerics_error::i() const noexcept { return i_; }
std::size_t numerics_error::j() const noexcept { return j_; }

frame read_frame(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    throw error("cannot open frame file: " + file.string());
  }
  char magic[4] = {};
  in.read(magic, 4);
  if (!in || std::memcmp(magic, kMagic, 4) != 0) {
    throw error("bad frame magic: " + file.string());
  }
  const std::uint32_t version = read_u32(in);
  if (version != kVersion) {
    throw error("unknown frame version: " + std::to_string(version));
  }
  frame result;
  result.width = read_u32(in);
  result.height = read_u32(in);
  result.step = read_u32(in);
  if (result.width == 0 || result.height == 0) {
    throw error("invalid frame dimensions");
  }
  const std::size_t expected = static_cast<std::size_t>(result.width) * result.height;
  result.values.reserve(expected);
  for (std::size_t k = 0; k < expected; ++k) {
    result.values.push_back(read_double(in));
  }
  return result;
}

struct bench::impl {
  using barrier_type = std::barrier<std::function<void()>>;

  config cfg;
  std::size_t gw = 0;
  std::size_t gh = 0;
  std::size_t regions = 0;
  std::size_t threads = 0;
  double rho2 = 0;
  double gamma_rho = 0;
  std::size_t target_steps = 0;

  std::vector<double> cur;
  std::vector<double> prev;
  std::vector<std::pair<std::size_t, std::size_t>> ranges;

  std::atomic<bool> running{false};
  std::atomic<bool> stop_requested{false};
  std::atomic<bool> fault{false};
  std::atomic<bool> proceed{true};
  std::atomic<std::size_t> steps_done{0};

  std::mutex fault_mutex;
  std::size_t fault_region = 0;
  std::size_t fault_step = 0;
  std::size_t fault_i = 0;
  std::size_t fault_j = 0;

  std::mutex error_mutex;
  std::string error_message;

  std::vector<double> region_energy;
  std::vector<double> region_max;
  std::vector<std::pair<std::size_t, double>> energy;

  std::unique_ptr<barrier_type> barrier;

  explicit impl(config incoming) : cfg(std::move(incoming)) {
    validate();
    gw = cfg.grid_w;
    gh = cfg.grid_h;
    regions = cfg.regions;
    threads = (cfg.threads != 0) ? cfg.threads
                                 : static_cast<std::size_t>(std::clamp(
                                       static_cast<int>(std::thread::hardware_concurrency()), 2, 16));
    rho2 = cfg.rho * cfg.rho;
    gamma_rho = cfg.gamma * cfg.rho;

    build_ranges();
    build_initial_field();
    region_energy.assign(regions, 0.0);
    region_max.assign(regions, 0.0);
    barrier = std::make_unique<barrier_type>(static_cast<std::ptrdiff_t>(threads),
                                             [this] { on_phase_completed(); });
  }

  void validate() const {
    const double cfl = 1.0 / std::sqrt(2.0);
    if (!(cfg.rho > 0.0) || cfg.rho > cfl) {
      throw config_error("rho must be in (0, 1/sqrt(2)]");
    }
    if (!(cfg.gamma >= 0.0) || !std::isfinite(cfg.gamma)) {
      throw config_error("gamma must be finite and non-negative");
    }
    if (cfg.grid_w < 3 || cfg.grid_h < 3) {
      throw config_error("grid dimensions must be at least 3");
    }
    if (!cfg.initial) {
      throw config_error("initial field is required");
    }
    if (cfg.regions == 0) {
      throw config_error("at least one region is required");
    }
    if (!(cfg.eps_amp >= 0.0)) {
      throw config_error("eps_amp must be non-negative");
    }
  }

  void build_ranges() {
    const std::size_t base = gw / regions;
    const std::size_t extra = gw % regions;
    std::size_t row = 0;
    for (std::size_t r = 0; r < regions; ++r) {
      const std::size_t count = base + (r < extra ? 1 : 0);
      ranges.emplace_back(row, row + count);
      row += count;
    }
  }

  void build_initial_field() {
    cur.assign(gw * gh, 0.0);
    prev.assign(gw * gh, 0.0);
    for (std::size_t i = 0; i < gw; ++i) {
      const double x = (cfg.edges == boundary::periodic) ? static_cast<double>(i) / gw
                                                         : static_cast<double>(i) / (gw - 1);
      for (std::size_t j = 0; j < gh; ++j) {
        const double y = (cfg.edges == boundary::periodic) ? static_cast<double>(j) / gh
                                                           : static_cast<double>(j) / (gh - 1);
        const std::size_t idx = i * gh + j;
        const double value = cfg.initial(x, y);
        const double older = cfg.initial_prev ? cfg.initial_prev(x, y) : value;
        if (!std::isfinite(value) || !std::isfinite(older)) {
          throw config_error("initial field produced a non-finite value");
        }
        cur[idx] = value;
        prev[idx] = older;
        if (cfg.edges == boundary::fixed && is_boundary(i, j)) {
          cur[idx] = 0.0;
          prev[idx] = 0.0;
        }
      }
    }
  }

  static bool is_boundary(std::size_t i, std::size_t j, std::size_t gw, std::size_t gh) {
    return i == 0 || j == 0 || i + 1 == gw || j + 1 == gh;
  }

  bool is_boundary(std::size_t i, std::size_t j) const { return is_boundary(i, j, gw, gh); }

  double neighbor(std::size_t i, std::size_t j, int di, int dj,
                  const std::vector<double>& layer) const noexcept {
    std::ptrdiff_t ii = static_cast<std::ptrdiff_t>(i) + di;
    std::ptrdiff_t jj = static_cast<std::ptrdiff_t>(j) + dj;
    switch (cfg.edges) {
      case boundary::periodic:
        ii = (ii + static_cast<std::ptrdiff_t>(gw)) % static_cast<std::ptrdiff_t>(gw);
        jj = (jj + static_cast<std::ptrdiff_t>(gh)) % static_cast<std::ptrdiff_t>(gh);
        break;
      case boundary::reflective:
        if (ii < 0) {
          ii = 1;
        } else if (ii >= static_cast<std::ptrdiff_t>(gw)) {
          ii = static_cast<std::ptrdiff_t>(gw) - 2;
        }
        if (jj < 0) {
          jj = 1;
        } else if (jj >= static_cast<std::ptrdiff_t>(gh)) {
          jj = static_cast<std::ptrdiff_t>(gh) - 2;
        }
        break;
      case boundary::fixed:
        if (ii < 0 || jj < 0 || ii >= static_cast<std::ptrdiff_t>(gw) ||
            jj >= static_cast<std::ptrdiff_t>(gh)) {
          return 0.0;
        }
        break;
    }
    return layer[static_cast<std::size_t>(ii) * gh + static_cast<std::size_t>(jj)];
  }

  void set_error(std::string message) {
    std::lock_guard<std::mutex> lock(error_mutex);
    if (error_message.empty()) {
      error_message = std::move(message);
    }
  }

  void record_fault(std::size_t region, std::size_t step, std::size_t i, std::size_t j) {
    std::lock_guard<std::mutex> lock(fault_mutex);
    if (fault.load(std::memory_order_relaxed)) {
      return;
    }
    fault_region = region;
    fault_step = step;
    fault_i = i;
    fault_j = j;
    fault.store(true, std::memory_order_release);
  }

  void compute_region(std::size_t region, std::size_t step) {
    const auto [first, last] = ranges[region];
    double local_energy = 0.0;
    double local_max = 0.0;

    for (std::size_t i = first; i < last; ++i) {
      for (std::size_t j = 0; j < gh; ++j) {
        if (cfg.edges == boundary::fixed && is_boundary(i, j)) {
          continue;
        }
        const std::size_t idx = i * gh + j;
        const double old = prev[idx];
        const double center = cur[idx];
        const double right = neighbor(i, j, +1, 0, cur);
        const double left = neighbor(i, j, -1, 0, cur);
        const double down = neighbor(i, j, 0, +1, cur);
        const double up = neighbor(i, j, 0, -1, cur);
        const double updated = 2.0 * center - old +
                               rho2 * (right + left + down + up - 4.0 * center) -
                               gamma_rho * (center - old);
        prev[idx] = updated;
        if (!std::isfinite(updated)) {
          record_fault(region, step, i, j);
        }
        const double velocity = (updated - old) / (2.0 * cfg.rho);
        const double dx = right - left;
        const double dy = down - up;
        local_energy += 0.5 * velocity * velocity + 0.125 * (dx * dx + dy * dy);
        if (std::abs(updated) > local_max) {
          local_max = std::abs(updated);
        }
      }
    }

    if (cfg.fault_hook) {
      try {
        cfg.fault_hook(prev, step, region);
      } catch (const std::exception& ex) {
        set_error(ex.what());
        record_fault(region, step, first, 0);
      }
    }
    if (cfg.fault_hook) {
      for (std::size_t i = first; i < last; ++i) {
        for (std::size_t j = 0; j < gh; ++j) {
          if (!std::isfinite(prev[i * gh + j])) {
            record_fault(region, step, i, j);
          }
        }
      }
    }

    region_energy[region] = local_energy;
    region_max[region] = local_max;
  }

  void reset_region_stats() {
    std::fill(region_energy.begin(), region_energy.end(), 0.0);
    std::fill(region_max.begin(), region_max.end(), 0.0);
  }

  void on_phase_completed() {
    const std::size_t step = steps_done.load(std::memory_order_relaxed) + 1;
    if (fault.load(std::memory_order_acquire)) {
      proceed.store(false, std::memory_order_release);
      reset_region_stats();
      return;
    }

    double total_energy = 0.0;
    double amplitude = 0.0;
    for (std::size_t r = 0; r < regions; ++r) {
      total_energy += region_energy[r];
      amplitude = std::max(amplitude, region_max[r]);
    }
    if (cfg.track_energy) {
      energy.emplace_back(step - 1, total_energy);
    }

    cur.swap(prev);
    steps_done.store(step, std::memory_order_release);

    bool finish = stop_requested.load(std::memory_order_acquire) ||
                  (cfg.early_stop && amplitude < cfg.eps_amp) || step >= target_steps;

    if (cfg.step_hook) {
      try {
        cfg.step_hook(step);
      } catch (const std::exception& ex) {
        set_error(ex.what());
        finish = true;
      } catch (...) {
        set_error("step hook threw an unknown exception");
        finish = true;
      }
      finish = finish || stop_requested.load(std::memory_order_acquire);
    }

    if (cfg.snapshot_period != 0 && step % cfg.snapshot_period == 0) {
      const auto name = cfg.frame_dir / ("frame_" + padded_step(step) + ".bin");
      try {
        write_frame_file(name, static_cast<std::uint32_t>(gw), static_cast<std::uint32_t>(gh),
                         static_cast<std::uint32_t>(step), cur);
      } catch (const std::exception& ex) {
        set_error(ex.what());
        finish = true;
      }
    }

    proceed.store(!finish, std::memory_order_release);
    reset_region_stats();
  }

  void execute(std::size_t limit) {
    bool expected = false;
    if (!running.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
      throw error("run() is already active");
    }
    if (limit == 0) {
      running.store(false, std::memory_order_release);
      return;
    }
    target_steps = steps_done.load(std::memory_order_acquire) + limit;
    stop_requested.store(false, std::memory_order_release);
    fault.store(false, std::memory_order_release);
    proceed.store(true, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(error_mutex);
      error_message.clear();
    }

    std::vector<std::thread> pool;
    pool.reserve(threads);
    const auto worker = [this](std::size_t tid) {
      try {
        for (;;) {
          if (!proceed.load(std::memory_order_acquire)) {
            break;
          }
          const std::size_t step = steps_done.load(std::memory_order_acquire) + 1;
          for (std::size_t r = tid; r < regions; r += threads) {
            compute_region(r, step);
          }
          barrier->arrive_and_wait();
          if (!proceed.load(std::memory_order_acquire)) {
            break;
          }
        }
      } catch (const std::exception& ex) {
        set_error(ex.what());
        fault.store(true, std::memory_order_release);
        barrier->arrive_and_wait();
      } catch (...) {
        set_error("unknown worker exception");
        fault.store(true, std::memory_order_release);
        barrier->arrive_and_wait();
      }
    };
    for (std::size_t tid = 0; tid < threads; ++tid) {
      pool.emplace_back(worker, tid);
    }
    for (auto& thread : pool) {
      thread.join();
    }
    running.store(false, std::memory_order_release);

    if (fault.load(std::memory_order_acquire)) {
      std::lock_guard<std::mutex> lock(fault_mutex);
      throw numerics_error(fault_region, fault_step, fault_i, fault_j);
    }
    std::string message;
    {
      std::lock_guard<std::mutex> lock(error_mutex);
      message = error_message;
    }
    if (!message.empty()) {
      throw error(message);
    }
  }
};

bench::bench(config cfg) : impl_(std::make_unique<impl>(std::move(cfg))) {}
bench::~bench() = default;

void bench::run(std::size_t max_steps) { impl_->execute(max_steps); }

void bench::stop() noexcept { impl_->stop_requested.store(true, std::memory_order_release); }

void bench::snapshot(const std::filesystem::path& file) const {
  if (impl_->running.load(std::memory_order_acquire)) {
    throw error("snapshot() is not allowed during run()");
  }
  write_frame_file(file, static_cast<std::uint32_t>(impl_->gw),
                   static_cast<std::uint32_t>(impl_->gh),
                   static_cast<std::uint32_t>(impl_->steps_done.load(std::memory_order_acquire)),
                   impl_->cur);
}

const std::vector<double>& bench::field() const {
  if (impl_->running.load(std::memory_order_acquire)) {
    throw error("field() is not allowed during run()");
  }
  return impl_->cur;
}

std::size_t bench::steps_done() const noexcept {
  return impl_->steps_done.load(std::memory_order_acquire);
}

metrics bench::stats() const {
  metrics result;
  result.steps = steps_done();
  result.threads = impl_->threads;
  result.regions = impl_->regions;
  result.energy = impl_->energy;
  return result;
}

}  // namespace wavebench
