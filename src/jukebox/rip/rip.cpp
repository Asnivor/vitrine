// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/rip.h"

#include "cores/registry.h"
#include "host/media/media_files.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace vitrine::jukebox {

namespace {

std::string lower_extension(const std::filesystem::path& p) {
  auto e = p.extension().string();
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

// Keys held for a few frames, after a wait: how the machine is got going.
struct Press {
  int wait;                        // frames before
  std::vector<std::string> keys;   // held together
};

std::vector<Press> start_sequence(const std::string& machine) {
  if (machine == "ZXSpectrum16" || machine == "ZXSpectrum48") {
    return {{120, {"Key J"}}, {10, {"Key Symbol Shift", "Key P"}}, {10, {"Key Symbol Shift", "Key P"}}, {10, {"Key Return"}}};
  }
  if (machine == "Pentagon128" || machine == "Scorpion256") {
    // the menu's last item is TR-DOS (Up wraps to it); then RUN (R, in TR-DOS's keyword mode) runs "boot"
    return {{150, {"Key Up Cursor"}}, {12, {"Key Return"}}, {150, {"Key R"}}, {12, {"Key Return"}}};
  }
  return {{150, {"Key Return"}}};  // the 128 menu's Tape Loader, the +3's Loader
}

} // namespace

RipResult rip_media(const std::filesystem::path& file, const RipOptions& options) {
  const auto* factory = cores::find_core("zxspectrum");
  if (factory == nullptr) {
    throw std::runtime_error("no ZX Spectrum core");
  }
  RipResult result;
  const auto ext = lower_extension(file);
  result.machine = !options.machine.empty()            ? options.machine
                   : ext == ".dsk"                     ? "ZXSpectrum128Plus3"
                   : ext == ".trd" || ext == ".scl"    ? "Pentagon128"
                                                       : "ZXSpectrum128";
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("machine", result.machine);
  if (factory->sync_schema().find("flash_load") != nullptr) {
    sync.set("flash_load", true);  // standard ROM blocks load at once
  }
  sync.set("joystick1", std::string("NULL"));
  host::Session session(*factory, sync, emu::SettingsValues(factory->settings_schema()), options.session);

  auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = host::media_slot_for(file, *bay);
  if (!slot) {
    throw std::runtime_error(file.filename().string() + ": not a tape, disk or snapshot the Spectrum takes");
  }
  bool first = true;
  for (auto& f : host::read_media_files(file, *bay, *slot)) {
    if (first) {
      session.insert_media(*slot, std::move(f.data), std::move(f.name), std::move(f.path));
      first = false;
    } else {
      session.add_media(*slot, std::move(f.data), std::move(f.name), std::move(f.path));
    }
  }
  const bool snapshot = !bay->slots()[*slot].queues;

  AyRipper ripper(session);
  const auto& buttons = session.controller().buttons();
  auto input_for = [&](const std::vector<std::string>& keys) {
    auto in = session.make_input();
    for (const auto& k : keys) {
      for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].name == k) {
          in.set_pressed(i, true);
        }
      }
    }
    return in;
  };
  const auto idle = session.make_input();
  auto run = [&](const emu::InputFrame& in) {
    session.run_frame(in, {false, false});
    ripper.frame_done();
    ++result.frames;
  };
  if (!snapshot) {
    for (const auto& p : start_sequence(result.machine)) {
      for (int i = 0; i < p.wait; ++i) {
        run(idle);
      }
      const auto in = input_for(p.keys);
      for (int i = 0; i < 4; ++i) {
        run(in);
      }
    }
  }
  // A game waiting at "press any key" (or SPACE, or a menu's 1) plays nothing: with no music from
  // the interrupt for six seconds, keys are tried in turn.
  const std::vector<std::vector<std::string>> nudges = {{"Key Space"}, {"Key Return"}, {"Key 1"}, {"Key 0"}};
  std::size_t nudge = 0;
  std::uint64_t writes_seen = ripper.counts().interrupt_writes, quiet_since = result.frames;
  while (result.frames < options.max_frames) {
    run(idle);
    if (ripper.counts().interrupt_writes != writes_seen) {
      writes_seen = ripper.counts().interrupt_writes;
      quiet_since = result.frames;
    } else if (result.frames - quiet_since >= 300) {
      const auto in = input_for(nudges[nudge++ % nudges.size()]);
      for (int i = 0; i < 4; ++i) {
        run(in);
      }
      quiet_since = result.frames;
    }
    const auto& tunes = ripper.tunes();
    if (options.stop_after != 0 && tunes.size() >= options.stop_after &&
        tunes.back().registers.size() >= ripper.log_frames) {
      break;
    }
    if (options.progress && result.frames % 500 == 0) {
      const auto& c = ripper.counts();
      options.progress("frame " + std::to_string(result.frames) + ", " + std::to_string(tunes.size()) +
                       " tune(s); AY writes " + std::to_string(c.interrupt_writes) + " in interrupts, " +
                       std::to_string(c.other_writes) + " elsewhere; " + std::to_string(c.interrupts) + " interrupts");
    }
  }
  result.tunes = ripper.tunes();
  for (auto& t : result.tunes) {
    verify(t);
  }
  return result;
}

} // namespace vitrine::jukebox
