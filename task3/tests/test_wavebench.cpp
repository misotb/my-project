#include "mini_test.hpp"
#include "wavebench/wavebench.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <limits>
#include <mutex>
#include <thread>
#include <vector>

using wavebench::bench;
using wavebench::boundary;
using wavebench::config;
using wavebench::config_error;
using wavebench::error;
using wavebench::frame;
using wavebench::numerics_error;
using wavebench::read_frame;

namespace {

constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kCfl = 0.70710678118654752440084436210485;
using clock_type = std::chrono::steady_clock;

config make_config(boundary edges, std::size_t width = 16, std::size_t height = 12) {
  config cfg;
  cfg.grid_w = width;
  cfg.grid_h = height;
  cfg.rho = 0.5;
  cfg.gamma = 0.15;
  cfg.edges = edges;
  cfg.initial = [](double x, double y) { return 0.1 * std::sin(kPi * x) * std::sin(2.0 * y); };
  cfg.threads = 1;
  cfg.regions = 1;
  cfg.early_stop = false;
  cfg.eps_amp = 0.0;
  cfg.snapshot_period = 0;
  return cfg;
}

double oracle_neighbor(std::size_t i, std::size_t j, int di, int dj, const config& cfg,
                       const std::vector<double>& layer) {
  const std::size_t w = cfg.grid_w;
  const std::size_t h = cfg.grid_h;
  long long ii = static_cast<long long>(i) + di;
  long long jj = static_cast<long long>(j) + dj;
  switch (cfg.edges) {
    case boundary::periodic:
      ii = (ii + static_cast<long long>(w)) % static_cast<long long>(w);
      jj = (jj + static_cast<long long>(h)) % static_cast<long long>(h);
      break;
    case boundary::reflective:
      if (ii < 0) {
        ii = 1;
      } else if (ii >= static_cast<long long>(w)) {
        ii = static_cast<long long>(w) - 2;
      }
      if (jj < 0) {
        jj = 1;
      } else if (jj >= static_cast<long long>(h)) {
        jj = static_cast<long long>(h) - 2;
      }
      break;
    case boundary::fixed:
      if (ii < 0 || jj < 0 || ii >= static_cast<long long>(w) || jj >= static_cast<long long>(h)) {
        return 0.0;
      }
      break;
  }
  return layer[static_cast<std::size_t>(ii) * h + static_cast<std::size_t>(jj)];
}

std::vector<double> serial_oracle(const config& cfg, std::size_t steps) {
  const std::size_t w = cfg.grid_w;
  const std::size_t h = cfg.grid_h;
  const double rho2 = cfg.rho * cfg.rho;
  const double gamma_rho = cfg.gamma * cfg.rho;
  std::vector<double> cur(w * h, 0.0);
  std::vector<double> prev(w * h, 0.0);

  for (std::size_t i = 0; i < w; ++i) {
    const double x = (cfg.edges == boundary::periodic) ? static_cast<double>(i) / w
                                                       : static_cast<double>(i) / (w - 1);
    for (std::size_t j = 0; j < h; ++j) {
      const double y = (cfg.edges == boundary::periodic) ? static_cast<double>(j) / h
                                                         : static_cast<double>(j) / (h - 1);
      const std::size_t idx = i * h + j;
      const double value = cfg.initial(x, y);
      cur[idx] = value;
      prev[idx] = cfg.initial_prev ? cfg.initial_prev(x, y) : value;
      if (cfg.edges == boundary::fixed &&
          (i == 0 || j == 0 || i + 1 == w || j + 1 == h)) {
        cur[idx] = 0.0;
        prev[idx] = 0.0;
      }
    }
  }

  for (std::size_t step = 0; step < steps; ++step) {
    std::vector<double> next(w * h, 0.0);
    for (std::size_t i = 0; i < w; ++i) {
      for (std::size_t j = 0; j < h; ++j) {
        const std::size_t idx = i * h + j;
        if (cfg.edges == boundary::fixed &&
            (i == 0 || j == 0 || i + 1 == w || j + 1 == h)) {
          next[idx] = cur[idx];
          continue;
        }
        const double old = prev[idx];
        const double center = cur[idx];
        const double right = oracle_neighbor(i, j, +1, 0, cfg, cur);
        const double left = oracle_neighbor(i, j, -1, 0, cfg, cur);
        const double down = oracle_neighbor(i, j, 0, +1, cfg, cur);
        const double up = oracle_neighbor(i, j, 0, -1, cfg, cur);
        next[idx] = 2.0 * center - old + rho2 * (right + left + down + up - 4.0 * center) -
                    gamma_rho * (center - old);
      }
    }
    prev = cur;
    cur = std::move(next);
  }
  return cur;
}

void expect_bitwise(const std::vector<double>& actual, const std::vector<double>& expected,
                    const char* label) {
  if (actual.size() != expected.size()) {
    mini::report(__FILE__, __LINE__, std::string(label) + ": size mismatch");
    return;
  }
  for (std::size_t k = 0; k < actual.size(); ++k) {
    if (actual[k] != expected[k]) {
      mini::report(__FILE__, __LINE__, std::string(label) + ": bit mismatch at " +
                                         std::to_string(k) + " (" + std::to_string(actual[k]) +
                                         " vs " + std::to_string(expected[k]) + ")");
      return;
    }
  }
}

void expect_finite(const std::vector<double>& values) {
  for (std::size_t k = 0; k < values.size(); ++k) {
    if (!std::isfinite(values[k])) {
      mini::report(__FILE__, __LINE__, "non-finite value at " + std::to_string(k));
      return;
    }
  }
}

template <typename Action>
bool with_timeout(Action&& action, std::chrono::seconds limit) {
  std::mutex mutex;
  std::condition_variable ready;
  bool finished = false;
  std::thread worker([&] {
    action();
    {
      std::lock_guard<std::mutex> lock(mutex);
      finished = true;
    }
    ready.notify_all();
  });
  std::unique_lock<std::mutex> lock(mutex);
  const bool completed = ready.wait_for(lock, limit, [&] { return finished; });
  lock.unlock();
  if (!completed) {
    mini::report(__FILE__, __LINE__, "timeout expired; joining worker to keep owned objects alive");
  }
  worker.join();
  return completed;
}

std::filesystem::path temp_frames(const std::string& name) {
  std::filesystem::path path = std::filesystem::temp_directory_path() / ("wavebench_" + name);
  std::filesystem::remove_all(path);
  std::filesystem::create_directories(path);
  return path;
}

double l2_error(const bench& bench_ref, const config& cfg) {
  const double t = 0.25;
  double accumulator = 0.0;
  const std::size_t w = cfg.grid_w;
  const std::size_t h = cfg.grid_h;
  const double analytic_amplitude = std::cos(kPi * std::sqrt(2.0) * t);
  for (std::size_t i = 0; i < w; ++i) {
    const double x = static_cast<double>(i) / (w - 1);
    for (std::size_t j = 0; j < h; ++j) {
      const double y = static_cast<double>(j) / (h - 1);
      const double exact = std::sin(kPi * x) * std::sin(kPi * y) * analytic_amplitude;
      const double delta = bench_ref.field()[i * h + j] - exact;
      accumulator += delta * delta;
    }
  }
  return std::sqrt(accumulator / static_cast<double>(w * h));
}

}  // namespace

TEST(config_validation) {
  config cfg = make_config(boundary::periodic);
  cfg.rho = 0.9;
  EXPECT_THROWS(bench bad(cfg), config_error);
  cfg = make_config(boundary::periodic);
  cfg.rho = 0.0;
  EXPECT_THROWS(bench bad(cfg), config_error);
  cfg = make_config(boundary::periodic);
  cfg.grid_w = 0;
  EXPECT_THROWS(bench bad(cfg), config_error);
  cfg = make_config(boundary::periodic);
  cfg.grid_h = 2;
  EXPECT_THROWS(bench bad(cfg), config_error);
  cfg = make_config(boundary::periodic);
  cfg.initial = nullptr;
  EXPECT_THROWS(bench bad(cfg), config_error);
  cfg = make_config(boundary::periodic);
  cfg.regions = 0;
  EXPECT_THROWS(bench bad(cfg), config_error);
}

TEST(cfl_boundary_accepted) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.rho = 1.0 / std::sqrt(2.0);
  EXPECT_NEAR(cfg.rho, kCfl, 1e-15);
  bench instance(cfg);
  instance.run(3);
  EXPECT_EQ(instance.steps_done(), std::size_t{3});
  expect_finite(instance.field());
}

TEST(serial_oracle_16x12_50_steps) {
  config cfg = make_config(boundary::periodic, 16, 12);
  cfg.threads = 1;
  cfg.regions = 1;
  const auto reference = serial_oracle(cfg, 50);
  bench instance(cfg);
  instance.run(50);
  expect_bitwise(instance.field(), reference, "serial oracle 16x12");
}

TEST(multithread_bitwise_256x256_200_steps) {
  config cfg = make_config(boundary::periodic, 256, 256);
  cfg.threads = 1;
  cfg.regions = 4;
  const auto reference = serial_oracle(cfg, 200);
  const std::size_t thread_counts[] = {1, 2, 3, 8};
  const std::size_t region_counts[] = {4, 7, 17};
  for (const std::size_t threads : thread_counts) {
    for (const std::size_t regions : region_counts) {
      config current = cfg;
      current.threads = threads;
      current.regions = regions;
      bench instance(current);
      instance.run(200);
      expect_bitwise(instance.field(), reference, "multithread bitwise");
    }
  }
}

TEST(periodic_boundary_wrap_v2) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.initial = [](double x, double y) {
    const double dx = (x - 11.0 / 12.0) * 12.0;
    const double dy = (y - 4.0 / 9.0) * 9.0;
    return std::exp(-(dx * dx + dy * dy));
  };
  const auto reference = serial_oracle(cfg, 1);
  bench instance(cfg);
  instance.run(1);
  expect_bitwise(instance.field(), reference, "periodic wrap");
  ASSERT_TRUE(instance.field()[0 * 9 + 4] > 0.0);
  EXPECT_NEAR(instance.field()[0 * 9 + 4], reference[0 * 9 + 4], 0.0);
}

TEST(fixed_boundary_nodes_untouched) {
  config cfg = make_config(boundary::fixed, 12, 9);
  cfg.initial = [](double x, double y) { return std::sin(kPi * x) * std::sin(kPi * y); };
  cfg.threads = 3;
  cfg.regions = 4;
  bench instance(cfg);
  instance.run(10);
  expect_bitwise(instance.field(), serial_oracle(cfg, 10), "fixed boundary");
  for (std::size_t i = 0; i < 12; ++i) {
    for (std::size_t j = 0; j < 9; ++j) {
      if (i == 0 || j == 0 || i == 11 || j == 8) {
        EXPECT_NEAR(instance.field()[i * 9 + j], 0.0, 0.0);
      }
    }
  }
}

TEST(reflective_mirror_not_zero_speed) {
  config cfg = make_config(boundary::reflective, 12, 9);
  cfg.initial = [](double x, double y) {
    const double dx = (x - 1.0 / 12.0) * 12.0;
    return std::exp(-dx * dx) * std::sin(kPi * y);
  };
  cfg.threads = 2;
  cfg.regions = 3;
  bench instance(cfg);
  instance.run(3);
  expect_bitwise(instance.field(), serial_oracle(cfg, 3), "reflective mirror");
  ASSERT_TRUE(std::abs(instance.field()[0 * 9 + 4]) > 1e-6);
}

TEST(energy_monotonic_v2) {
  config cfg = make_config(boundary::periodic, 32, 24);
  cfg.initial = [](double x, double y) {
    return 0.1 * std::sin(2.0 * kPi * x) * std::sin(2.0 * kPi * y);
  };
  cfg.track_energy = true;
  cfg.threads = 4;
  cfg.regions = 5;
  bench instance(cfg);
  instance.run(1000);
  const auto profile = instance.stats().energy;
  EXPECT_EQ(profile.size(), std::size_t{1000});
  ASSERT_TRUE(!profile.empty());
  double largest_increase = 0.0;
  for (std::size_t k = 1; k < profile.size(); ++k) {
    const double relative = (profile[k].second - profile[k - 1].second) / profile[0].second;
    largest_increase = std::max(largest_increase, relative);
  }
  EXPECT_TRUE(largest_increase < 1e-12);
}

TEST(symmetry_1e12) {
  config cfg = make_config(boundary::fixed, 16, 12);
  cfg.gamma = 0.0;
  cfg.initial = [](double x, double y) {
    return std::sin(kPi * x) * std::cos(2.0 * kPi * (y - 0.5));
  };
  cfg.threads = 4;
  cfg.regions = 3;
  bench instance(cfg);
  instance.run(100);
  double maximum = 0.0;
  for (std::size_t i = 0; i < cfg.grid_w; ++i) {
    for (std::size_t j = 0; j < cfg.grid_h; ++j) {
      maximum = std::max(maximum,
                         std::abs(instance.field()[i * cfg.grid_h + j] -
                                  instance.field()[i * cfg.grid_h + (cfg.grid_h - 1 - j)]));
    }
  }
  EXPECT_TRUE(maximum <= 1e-12);
}

TEST(convergence_standing_wave_fixed) {
  config coarse = make_config(boundary::fixed, 17, 17);
  coarse.gamma = 0.0;
  coarse.initial = [](double x, double y) { return std::sin(kPi * x) * std::sin(kPi * y); };
  const double coarse_dt = coarse.rho / 16.0;
  coarse.initial_prev = [coarse_dt](double x, double y) {
    return (1.0 - kPi * kPi * coarse_dt * coarse_dt) * std::sin(kPi * x) * std::sin(kPi * y);
  };
  config fine = coarse;
  fine.grid_w = 33;
  fine.grid_h = 33;
  const double fine_dt = fine.rho / 32.0;
  fine.initial_prev = [fine_dt](double x, double y) {
    return (1.0 - kPi * kPi * fine_dt * fine_dt) * std::sin(kPi * x) * std::sin(kPi * y);
  };
  const std::size_t coarse_steps = static_cast<std::size_t>(0.25 * 16 / 0.5 + 0.5);
  const std::size_t fine_steps = static_cast<std::size_t>(0.25 * 32 / 0.5 + 0.5);
  bench coarse_bench(coarse);
  bench fine_bench(fine);
  coarse_bench.run(coarse_steps);
  fine_bench.run(fine_steps);
  const double coarse_error = l2_error(coarse_bench, coarse);
  const double fine_error = l2_error(fine_bench, fine);
  EXPECT_TRUE(fine_error > 0.0);
  EXPECT_TRUE(coarse_error / fine_error > 3.0);
}

TEST(control_run_v2) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.initial = [](double x, double y) {
    return 0.1 * std::sin((12.0 * kPi / 11.0) * x) * std::sin((9.0 * kPi / 8.0) * y);
  };
  cfg.threads = 1;
  cfg.regions = 1;
  bench instance(cfg);
  instance.run(1);
  EXPECT_NEAR(instance.field()[5 * 9 + 4], 0.093210124481, 1e-9);
  EXPECT_NEAR(instance.field()[0 * 9 + 4], 0.007043313921, 1e-9);
  instance.run(1);
  EXPECT_NEAR(instance.field()[5 * 9 + 4], 0.082435574640, 1e-9);
  EXPECT_NEAR(instance.field()[0 * 9 + 4], 0.018162072539, 1e-9);
}

TEST(two_layers_are_independent) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 3;
  cfg.regions = 4;
  cfg.initial_prev = [](double x, double y) {
    return 2.0 * 0.1 * std::sin(kPi * x) * std::sin(2.0 * y);
  };
  bench instance(cfg);
  instance.run(1);
  expect_bitwise(instance.field(), serial_oracle(cfg, 1), "two layers");
  config single_layer = cfg;
  single_layer.initial_prev = nullptr;
  const auto other = serial_oracle(single_layer, 1);
  EXPECT_TRUE(instance.field()[4 * 9 + 4] != other[4 * 9 + 4]);
}

TEST(damping_applied_to_difference) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.initial = [](double, double) { return 1.0; };
  cfg.threads = 3;
  cfg.regions = 4;
  bench constant(cfg);
  constant.run(1);
  for (const double value : constant.field()) {
    EXPECT_NEAR(value, 1.0, 1e-12);
  }
  cfg.initial_prev = [](double, double) { return 0.9; };
  bench moving(cfg);
  moving.run(1);
  expect_bitwise(moving.field(), serial_oracle(cfg, 1), "damping difference");
  EXPECT_NEAR(moving.field()[4 * 9 + 4], 1.0925, 1e-12);
}

TEST(barrier_between_steps_not_regions) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 2;
  cfg.regions = 6;
  const auto reference = serial_oracle(cfg, 10);
  bench instance(cfg);
  EXPECT_TRUE(with_timeout([&] { instance.run(10); }, std::chrono::seconds{10}));
  expect_bitwise(instance.field(), reference, "barrier placement");
}

TEST(early_stop_amplitude_v2) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.initial = [](double x, double y) { return 0.1 * std::sin(2 * kPi * x) * std::sin(2 * kPi * y); };
  cfg.early_stop = true;
  cfg.eps_amp = 1e-4;
  cfg.threads = 4;
  cfg.regions = 3;
  bench instance(cfg);
  instance.run(10000);
  const std::size_t completed = instance.steps_done();
  EXPECT_TRUE(completed < 10000);
  EXPECT_TRUE(completed > 10);
  const auto reference = serial_oracle(cfg, completed);
  expect_bitwise(instance.field(), reference, "early stop frame");
}

TEST(stop_button_timeout) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 4;
  cfg.regions = 5;
  std::promise<void> reached;
  std::future<void> reached_future = reached.get_future();
  std::promise<void> proceed;
  std::future<void> proceed_future = proceed.get_future();
  cfg.step_hook = [&](std::size_t step) {
    if (step == 5) {
      reached.set_value();
      proceed_future.wait();
    }
  };
  bench instance(cfg);
  std::thread controller([&] {
    reached_future.wait();
    instance.stop();
    proceed.set_value();
  });
  const bool finished = with_timeout([&] { instance.run(10000); }, std::chrono::seconds{10});
  controller.join();
  EXPECT_TRUE(finished);
  EXPECT_EQ(instance.steps_done(), std::size_t{5});
  expect_bitwise(instance.field(), serial_oracle(cfg, 5), "stop frame");
}

TEST(nan_fault_no_deadlock) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 4;
  cfg.regions = 4;
  cfg.fault_hook = [](std::vector<double>& next, std::size_t step, std::size_t region) {
    if (step == 3 && region == 1) {
      next[4 * 9 + 5] = std::numeric_limits<double>::quiet_NaN();
    }
  };
  bench instance(cfg);
  bool caught = false;
  std::size_t reported_region = 99;
  std::size_t reported_step = 99;
  std::size_t reported_i = 99;
  std::size_t reported_j = 99;
  const bool finished = with_timeout(
      [&] {
        try {
          instance.run(100);
        } catch (const numerics_error& ex) {
          caught = true;
          reported_region = ex.region();
          reported_step = ex.step();
          reported_i = ex.i();
          reported_j = ex.j();
        }
      },
      std::chrono::seconds{10});
  EXPECT_TRUE(finished);
  EXPECT_TRUE(caught);
  EXPECT_EQ(reported_region, std::size_t{1});
  EXPECT_EQ(reported_step, std::size_t{3});
  EXPECT_EQ(reported_i, std::size_t{4});
  EXPECT_EQ(reported_j, std::size_t{5});
  EXPECT_EQ(instance.steps_done(), std::size_t{2});
  expect_bitwise(instance.field(), serial_oracle(cfg, 2), "frame after fault");
}

TEST(regions_threads_inverted_no_deadlock) {
  config cfg = make_config(boundary::periodic, 12, 9);
  const auto reference = serial_oracle(cfg, 5);
  config few_threads = cfg;
  few_threads.threads = 1;
  few_threads.regions = 8;
  bench first(few_threads);
  EXPECT_TRUE(with_timeout([&] { first.run(5); }, std::chrono::seconds{10}));
  expect_bitwise(first.field(), reference, "more regions than threads");
  config many_threads = cfg;
  many_threads.threads = 16;
  many_threads.regions = 1;
  bench second(many_threads);
  EXPECT_TRUE(with_timeout([&] { second.run(5); }, std::chrono::seconds{10}));
  expect_bitwise(second.field(), reference, "more threads than regions");
}

TEST(stop_then_resume_equals_continuous) {
  config cfg = make_config(boundary::periodic, 16, 12);
  cfg.threads = 4;
  cfg.regions = 5;
  const auto reference = serial_oracle(cfg, 25);
  bench continuous(cfg);
  continuous.run(25);
  expect_bitwise(continuous.field(), reference, "continuous");

  std::promise<void> reached;
  std::future<void> reached_future = reached.get_future();
  std::promise<void> proceed;
  std::future<void> proceed_future = proceed.get_future();
  config interrupted = cfg;
  interrupted.step_hook = [&](std::size_t step) {
    if (step == 5) {
      reached.set_value();
      proceed_future.wait();
    }
  };
  bench resumed(interrupted);
  std::thread controller([&] {
    reached_future.wait();
    resumed.stop();
    proceed.set_value();
  });
  EXPECT_TRUE(with_timeout([&] { resumed.run(25); }, std::chrono::seconds{10}));
  controller.join();
  EXPECT_EQ(resumed.steps_done(), std::size_t{5});
  EXPECT_TRUE(with_timeout([&] { resumed.run(20); }, std::chrono::seconds{10}));
  EXPECT_EQ(resumed.steps_done(), std::size_t{25});
  expect_bitwise(resumed.field(), reference, "stop and resume");
}

TEST(snapshot_roundtrip_and_period) {
  const auto directory = temp_frames("frames");
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 3;
  cfg.regions = 4;
  cfg.snapshot_period = 24;
  cfg.frame_dir = directory;
  bench instance(cfg);
  instance.run(50);
  EXPECT_TRUE(std::filesystem::exists(directory / "frame_0024.bin"));
  EXPECT_TRUE(std::filesystem::exists(directory / "frame_0048.bin"));
  EXPECT_FALSE(std::filesystem::exists(directory / "frame_0050.bin"));

  const frame periodic_frame = read_frame(directory / "frame_0024.bin");
  EXPECT_EQ(periodic_frame.width, std::uint32_t{12});
  EXPECT_EQ(periodic_frame.height, std::uint32_t{9});
  EXPECT_EQ(periodic_frame.step, std::uint32_t{24});
  expect_bitwise(periodic_frame.values, serial_oracle(cfg, 24), "frame 0024");

  const auto manual = directory / "manual.bin";
  instance.snapshot(manual);
  const frame read_back = read_frame(manual);
  EXPECT_EQ(read_back.step, std::uint32_t{50});
  expect_bitwise(read_back.values, instance.field(), "snapshot round trip");

  std::ifstream source(manual, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
  source.close();
  ASSERT_TRUE(bytes.size() >= 8);
  bytes[4] = 2;
  bytes[5] = 0;
  bytes[6] = 0;
  bytes[7] = 0;
  const auto wrong_version = directory / "wrong_version.bin";
  std::ofstream output(wrong_version, std::ios::binary);
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  output.close();
  EXPECT_THROWS((void)read_frame(wrong_version), error);
}

TEST(snapshot_outside_workers) {
  const auto directory = temp_frames("outside_workers");
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 3;
  cfg.regions = 4;
  cfg.snapshot_period = 0;
  std::atomic<bool> field_blocked{false};
  std::atomic<bool> snapshot_blocked{false};
  bench* pointer = nullptr;
  cfg.step_hook = [&](std::size_t step) {
    if (step != 1) {
      return;
    }
    try {
      (void)pointer->field();
    } catch (const error&) {
      field_blocked.store(true);
    }
    try {
      pointer->snapshot(directory / "must_not_exist.bin");
    } catch (const error&) {
      snapshot_blocked.store(true);
    }
  };
  bench instance(cfg);
  pointer = &instance;
  instance.run(3);
  EXPECT_TRUE(field_blocked.load());
  EXPECT_TRUE(snapshot_blocked.load());
  EXPECT_FALSE(std::filesystem::exists(directory / "must_not_exist.bin"));
}

TEST(metrics_steps_done) {
  config cfg = make_config(boundary::periodic, 12, 9);
  cfg.threads = 3;
  cfg.regions = 4;
  cfg.track_energy = true;
  cfg.snapshot_period = 0;
  bench instance(cfg);
  EXPECT_EQ(instance.steps_done(), std::size_t{0});
  instance.run(7);
  EXPECT_EQ(instance.steps_done(), std::size_t{7});
  const auto stats = instance.stats();
  EXPECT_EQ(stats.steps, std::size_t{7});
  EXPECT_EQ(stats.threads, std::size_t{3});
  EXPECT_EQ(stats.regions, std::size_t{4});
  EXPECT_EQ(stats.energy.size(), std::size_t{7});
  EXPECT_EQ(stats.energy.back().first, std::size_t{6});
  EXPECT_TRUE(std::isfinite(stats.energy.back().second));
}

TEST(stress_8_threads_512_2000) {
  config cfg = make_config(boundary::periodic, 512, 512);
  cfg.threads = 8;
  cfg.regions = 13;
  cfg.early_stop = false;
  bench instance(cfg);
  EXPECT_TRUE(with_timeout([&] { instance.run(2000); }, std::chrono::seconds{400}));
  EXPECT_EQ(instance.steps_done(), std::size_t{2000});
  expect_finite(instance.field());
}

TEST(tsan_invariants_suite) {
  const auto directory = temp_frames("tsan_suite");
  config cfg = make_config(boundary::periodic, 32, 24);
  cfg.threads = 8;
  cfg.regions = 11;
  cfg.snapshot_period = 12;
  cfg.frame_dir = directory;
  const auto reference = serial_oracle(cfg, 30);

  std::promise<void> reached;
  std::future<void> reached_future = reached.get_future();
  std::promise<void> proceed;
  std::future<void> proceed_future = proceed.get_future();
  cfg.step_hook = [&](std::size_t step) {
    if (step == 10) {
      reached.set_value();
      proceed_future.wait();
    }
  };
  bench instance(cfg);
  std::thread controller([&] {
    reached_future.wait();
    instance.stop();
    proceed.set_value();
  });
  EXPECT_TRUE(with_timeout([&] { instance.run(30); }, std::chrono::seconds{20}));
  controller.join();
  EXPECT_EQ(instance.steps_done(), std::size_t{10});

  EXPECT_TRUE(with_timeout([&] { instance.run(20); }, std::chrono::seconds{20}));
  EXPECT_EQ(instance.steps_done(), std::size_t{30});
  expect_bitwise(instance.field(), reference, "tsan invariants");
  EXPECT_TRUE(std::filesystem::exists(directory / "frame_0012.bin"));
  EXPECT_TRUE(std::filesystem::exists(directory / "frame_0024.bin"));
}

int main(int argc, char** argv) {
  if (argc > 1 && std::string(argv[1]) == "--list") {
    for (const auto& test : mini::registry()) {
      std::cout << test.name << '\n';
    }
    return 0;
  }
  const std::string filter = (argc > 1) ? argv[1] : "";
  return mini::run(filter) == 0 ? 0 : 1;
}
