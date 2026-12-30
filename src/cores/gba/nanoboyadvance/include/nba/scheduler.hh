// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/scheduler.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/integer.hh>
#include <nba/archive.hh>
#include <nba/log.hh>
#include <functional>
#include <limits>

namespace nba::core {

struct Scheduler {
  template<class T>
  using EventMethod = void (T::*)();

  template<class T>
  using EventMethodWithUserData = void (T::*)(u64);

  enum class EventClass : u16 {
    // ARM
    ARM_ldm_usermode_conflict,

    // PPU
    PPU_hdraw_vdraw,
    PPU_hblank_vdraw,
    PPU_hdraw_vblank,
    PPU_hblank_vblank,
    PPU_begin_sprite_fetch,
    PPU_update_vcount_flag,
    PPU_video_dma,
    PPU_latch_dispcnt,

    PPU_hblank_irq,
    PPU_vblank_irq,
    PPU_vcount_irq,

    // APU
    APU_mixer,
    APU_sequencer,
    APU_PSG1_generate,
    APU_PSG2_generate,
    APU_PSG3_generate,
    APU_PSG4_generate,

    // IRQ controller
    IRQ_write_io,
    IRQ_update_ie_and_if,
    IRQ_update_irq_line,

    // Timers
    TM_overflow,
    TM_write_reload,
    TM_write_control,

    // DMA
    DMA_activated,

    // Backup memory
    EEPROM_ready,

    SIO_transfer_done,

    EndOfQueue,
    Count
  };

  struct Event {
    u64 timestamp;

    u64 UID() const { return uid; }

  private:
    friend class Scheduler;
    int handle;
    u64 key;
    u64 uid;
    u64 user_data;
    EventClass event_class;
  };

  Scheduler() {
    Register(EventClass::EndOfQueue, this, &Scheduler::EndOfQueue);

    for(int i = 0; i < kMaxEvents; i++) {
      heap[i] = new Event();
      heap[i]->handle = i;
    }

    for(int i = 0; i < (int)EventClass::Count; i++) {
      callbacks[i] = [](u64 user_data) {
        ATOM_PANIC("Unhandled event class");
      };
    }

    Reset();
  }

 ~Scheduler() {
    for(int i = 0; i < kMaxEvents; i++) {
      delete heap[i];
    }
  }

  void Reset() {
    heap_size = 0;
    timestamp_now = 0;
    next_uid = 1;

    Add(std::numeric_limits<u64>::max(), EventClass::EndOfQueue);
  }

  auto GetTimestampNow() const -> u64 {
    return timestamp_now;
  }

  void SetTimestampNow(u64 timestamp) {
    timestamp_now = timestamp;
  }

  auto GetTimestampTarget() const -> u64 {
    return heap[0]->timestamp;
  }

  auto GetRemainingCycleCount() const -> int {
    return int(GetTimestampTarget() - GetTimestampNow());
  }

  void AddCycles(int cycles) {
    auto timestamp_next = timestamp_now + cycles;
    Step(timestamp_next);
    timestamp_now = timestamp_next;
  }

  template<class T>
  void Register(EventClass event_class, T* object, EventMethod<T> method, uint priority = 0) {
    callbacks[(int)event_class] = [object, method](u64 user_data) {
      (object->*method)();
    };
  }

  template<class T>
  void Register(EventClass event_class, T* object, EventMethodWithUserData<T> method, uint priority = 0) {
    callbacks[(int)event_class] = [object, method](u64 user_data) {
      (object->*method)(user_data);
    };
  }

  auto Add(u64 delay, EventClass event_class, uint priority = 0, u64 user_data = 0) -> Event* {
    int n = heap_size++;
    int p = Parent(n);

    if(heap_size > kMaxEvents) [[unlikely]] {
      ATOM_PANIC("Reached maximum number of events.");
    }

    if(priority > 3) [[unlikely]] {
      ATOM_PANIC("Priority must be between 0 and 3.");
    }

    auto event = heap[n];
    event->timestamp = GetTimestampNow() + delay;
    event->key = (event->timestamp << 2) | priority;
    event->uid = next_uid++;
    event->user_data = user_data;
    event->event_class = event_class;

    while(n != 0 && heap[p]->key > heap[n]->key) {
      Swap(n, p);
      n = p;
      p = Parent(n);
    }

    return event;
  }

  void Cancel(Event* event) {
    Remove(event->handle);
  }

  auto GetEventByUID(u64 uid) -> Event* {
    for(int i = 0; i < heap_size; i++) {
      auto event = heap[i];

      if(event->uid == uid) {
        return event;
      }
    }

    return nullptr;
  }

  void Sync(Archive& archive);

private:
  static constexpr int kMaxEvents = 64;

  static constexpr int Parent(int n) { return (n - 1) / 2; }
  static constexpr int LeftChild(int n) { return n * 2 + 1; }
  static constexpr int RightChild(int n) { return n * 2 + 2; }

  void Step(u64 timestamp_next) {
    while(heap[0]->timestamp <= timestamp_next && heap_size > 0) {
      auto event = heap[0];
      timestamp_now = event->timestamp;
      callbacks[(int)event->event_class](event->user_data);
      Remove(event->handle);
    }
  }

  void Remove(int n) {
    Swap(n, --heap_size);

    int p = Parent(n);
    if(n != 0 && heap[p]->key > heap[n]->key) {
      do {
        Swap(n, p);
        n = p;
        p = Parent(n);
      } while(n != 0 && heap[p]->key > heap[n]->key);
    } else {
      Heapify(n);
    }
  }

  void Swap(int i, int j) {
    auto tmp = heap[i];
    heap[i] = heap[j];
    heap[j] = tmp;
    heap[i]->handle = i;
    heap[j]->handle = j;
  }

  void Heapify(int n) {
    int l = LeftChild(n);
    int r = RightChild(n);

    if(l < heap_size && heap[l]->key < heap[n]->key) {
      Swap(l, n);
      Heapify(l);
    }

    if(r < heap_size && heap[r]->key < heap[n]->key) {
      Swap(r, n);
      Heapify(r);
    }
  }

  void EndOfQueue() {
    ATOM_PANIC("Reached end of the event queue.");
  }

  Event* heap[kMaxEvents];
  int heap_size;
  u64 timestamp_now;
  u64 next_uid;

  std::function<void(u64)> callbacks[(int)EventClass::Count];
};

inline u64 GetEventUID(Scheduler::Event* event) {
  return event ? event->UID() : 0;
}

} // namespace nba::core
