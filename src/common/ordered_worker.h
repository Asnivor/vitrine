// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_M_X64) || defined(__x86_64__)
#include <emmintrin.h>
#elif defined(_M_ARM64)
#include <intrin.h>
#endif

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324) // padded, as asked for
#endif

namespace vitrine {

// A thread that carries out orders one after the other, exactly as they were given. A core may use one only under these
// rules, which make what comes out the same however the threads run:
//  - the orders say everything that `Handler` needs, and it looks at nothing that the giver may change meanwhile;
//  - nothing goes back to the giver but by `settle`, after which all is done and the thread touches nothing;
//  - when the giver settles depends on the emulation alone, never on how far the thread has come.
// `push`, `publish` and `settle` belong to the giver's thread. None of them allocates.
// The thread tells how far it is after every `kReport` orders, and when it has no more.
template <class Order, class Handler, std::uint64_t kReport = 256>
class OrderedWorker {
  static_assert(std::is_trivially_copyable_v<Order>);

public:
  // `patience`: how many times the thread looks for orders before it sleeps. To wake it takes longer than many an
  // order.
  explicit OrderedWorker(Handler handler, int patience = kSpins)
      : handler_(std::move(handler)), patience_(patience), orders_(kSize), thread_([this] { work(); }) {}
  OrderedWorker(const OrderedWorker&) = delete;
  OrderedWorker& operator=(const OrderedWorker&) = delete;
  ~OrderedWorker() {
    settle();
    {
      const std::scoped_lock lock(mutex_);
      ends_ = true;
    }
    wake_.notify_one();
    thread_.join();
  }

  // Whether this computer has processors to spare: as many as there are busy threads, and some for everything else. It
  // only decides how fast things go.
  [[nodiscard]] static bool worthwhile(unsigned least = 4) {
    const unsigned processors = std::thread::hardware_concurrency();
    return processors == 0 || processors >= least;
  }

  void push(const Order& order) {
    if (given_ - seen_done_ == kSize) {
      make_room();
    }
    orders_[given_ % kSize] = order;
    ++given_;
    if (given_ - told_ == kMostUntold) {
      publish();
    }
  }
  // The thread learns of the orders so far.
  void publish() {
    if (told_ == given_) {
      return;
    }
    told_ = given_;
    published_.store(given_); // before looking whether it sleeps, as it looks for orders after saying that it will
    if (sleeps_.load()) {
      { const std::scoped_lock lock(mutex_); }
      wake_.notify_one();
    }
  }
  // Whether all orders are carried out. Never for a core: the answer depends on the computer.
  [[nodiscard]] bool idle() {
    publish();
    seen_done_ = done_.load(std::memory_order_acquire);
    return seen_done_ == given_;
  }
  // How many orders were carried out when the giver last looked. Only to save a `settle(order)` its work.
  [[nodiscard]] std::uint64_t done() const { return seen_done_; }
  // How many are by now. For another worker whose orders say that they come after some of these.
  [[nodiscard]] std::uint64_t reached() const { return done_.load(std::memory_order_acquire); }
  // Until the first `order` orders are carried out. The thread may be busy with later ones, and with what belongs to
  // them.
  void settle(std::uint64_t order) {
    publish();
    wait_until([this, order] { return seen_done_ >= order; });
  }
  // Until all orders are carried out.
  void settle() {
    publish();
    wait_until([this] { return seen_done_ == given_; });
  }

  // For a thread that waits for something short: lets another one have the processor after a while.
  static void breathe(int& turns) {
    pause();
    if (++turns > kSpins) {
      std::this_thread::yield();
    }
  }

private:
  static constexpr std::size_t kSize = std::size_t{1} << 15, kMostUntold = kSize / 8;
  static constexpr int kSpins = 4000;

  // Two threads may share one core of the processor: one that only waits lets the other have most of it.
  static void pause() {
#if defined(_M_X64) || defined(__x86_64__)
    _mm_pause();
#elif defined(_M_ARM64)
    __yield();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
  }
  template <class Reached>
  void wait_until(Reached reached) {
    int turns = 0;
    for (;;) {
      seen_done_ = done_.load(std::memory_order_acquire);
      if (reached()) {
        return;
      }
      breathe(turns);
    }
  }
  void make_room() {
    seen_done_ = done_.load(std::memory_order_acquire);
    if (given_ - seen_done_ == kSize) {
      publish();
      wait_until([this] { return given_ - seen_done_ <= kSize / 2; });
    }
  }

  void work() {
    std::uint64_t done = 0;
    for (;;) {
      const std::uint64_t until = next_orders(done);
      if (until == done) {
        return;
      }
      while (done != until) {
        handler_(orders_[done % kSize]);
        ++done;
        if (done % kReport == 0) {
          done_.store(done, std::memory_order_release);
        }
      }
      done_.store(done, std::memory_order_release);
    }
  }
  // How many orders there are now, once there are more than `done`; `done` itself at the end.
  std::uint64_t next_orders(std::uint64_t done) {
    for (int turns = 0; turns < patience_; ++turns) {
      if (const std::uint64_t now = published_.load(std::memory_order_acquire); now != done) {
        return now;
      }
      pause();
    }
    std::unique_lock lock(mutex_);
    sleeps_.store(true);
    wake_.wait(lock, [&] { return ends_ || published_.load() != done; });
    sleeps_.store(false);
    return published_.load();
  }

  Handler handler_;
  int patience_;
  std::vector<Order> orders_;
  // The giver's.
  std::uint64_t given_ = 0, told_ = 0, seen_done_ = 0;
  // Between the two, each on a line of the cache of its own.
  alignas(64) std::atomic<std::uint64_t> published_{0};
  alignas(64) std::atomic<std::uint64_t> done_{0};
  alignas(64) std::atomic<bool> sleeps_{false};
  std::mutex mutex_;
  std::condition_variable wake_;
  bool ends_ = false;
  std::thread thread_; // last: it starts at once
};

} // namespace vitrine

#ifdef _MSC_VER
#pragma warning(pop)
#endif
