// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/sid_ripper.h"

#include "cores/jukebox/sid_file.h"
#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "host/media/media_files.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace vitrine::jukebox {

namespace {

// The bits of each SID register that do anything: what is compared.
constexpr std::array<std::uint8_t, 25> kRegisterMask = {0xFF, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF, 0xFF,  // voice 1
                                                        0xFF, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF, 0xFF,  // voice 2
                                                        0xFF, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF, 0xFF,  // voice 3
                                                        0x07, 0xFF, 0xFF, 0xFF};                    // filter, volume

std::vector<std::uint16_t> common_prefix(const std::vector<std::uint16_t>& a, const std::vector<std::uint16_t>& b) {
  std::size_t n = 0;
  while (n < a.size() && n < b.size() && a[n] == b[n]) {
    ++n;
  }
  return {a.begin(), a.begin() + static_cast<std::ptrdiff_t>(n)};
}

// The routine the interrupt's handler calls on the way to the writes; the handler itself if it writes them (which
// can't be a PSID's PLAY: it ends with RTI).
std::uint16_t play_of(const std::vector<std::uint16_t>& path) { return path.size() > 1 ? path[1] : path.front(); }

constexpr std::size_t kLaterStart = 3;  // the second start: this many frames into the tune

bool same_registers(const std::array<std::uint8_t, 25>& a, const std::array<std::uint8_t, 25>& b) {
  for (std::size_t i = 0; i < 25; ++i) {
    if (((a[i] ^ b[i]) & kRegisterMask[i]) != 0) {
      return false;
    }
  }
  return true;
}

} // namespace

SidRipper::SidRipper(host::Session& session) : session_(session) {
  auto* hooks = session.core().service<emu::ExecHooks>();
  auto* domains = session.core().service<emu::MemoryDomains>();
  ram_ = domains != nullptr ? domains->main_memory() : nullptr;
  if (hooks == nullptr || ram_ == nullptr || ram_->size() < 0x10000 ||
      !hooks->set_step_hook([this](const emu::ExecHooks::Step& s) {
        step(static_cast<std::uint16_t>(s.pc), static_cast<std::uint16_t>(s.sp), s.interrupt);
      }) ||
      !hooks->set_port_write_hook([this](std::uint64_t a, std::uint8_t v) { io_write(static_cast<std::uint16_t>(a), v); }) ||
      !hooks->set_ram_access_hook([this](std::uint64_t a, bool) { ram_access(static_cast<std::uint16_t>(a)); })) {
    throw std::runtime_error("this machine can't be watched for its SID music");
  }
  previous_ram_.resize(0x10000);
  for (std::size_t i = 0; i < previous_ram_.size(); ++i) {
    previous_ram_[i] = ram_->peek(i);
  }
}

SidRipper::~SidRipper() {
  if (auto* hooks = session_.core().service<emu::ExecHooks>()) {
    hooks->set_step_hook({});
    hooks->set_port_write_hook({});
    hooks->set_ram_access_hook({});
  }
}

// A shadow stack of routine entries: an interrupt enters its handler (the 6510 pushes three bytes), a JSR enters a
// routine (the only instruction that lowers S by exactly two), and a routine is left once S rises above where it was
// on entry (RTS, RTI, or anything that unwinds past it).
void SidRipper::step(std::uint16_t pc, std::uint16_t sp, bool interrupt) {
  while (!stack_.empty() && sp > stack_.back().sp) {
    stack_.pop_back();
  }
  if (interrupt) {
    ++counts_.interrupts;
    stack_.push_back({pc, sp, true});
  } else if (sp == static_cast<std::uint16_t>(prev_sp_ - 2)) {
    stack_.push_back({pc, sp, false});
  }
  if (stack_.size() > 128) {
    stack_.erase(stack_.begin(), stack_.begin() + 64);  // lost track (a stack switch): keep going
  }
  prev_sp_ = sp;
}

bool SidRipper::in_interrupt() const {
  return std::any_of(stack_.begin(), stack_.end(), [](const Frame& f) { return f.interrupt; });
}

std::optional<std::vector<std::uint16_t>> SidRipper::interrupt_path() const {
  for (std::size_t i = stack_.size(); i-- > 0;) {
    if (stack_[i].interrupt) {
      std::vector<std::uint16_t> path;
      for (std::size_t j = i; j < stack_.size(); ++j) {
        path.push_back(stack_[j].entry);
      }
      return path;
    }
  }
  return std::nullopt;
}

void SidRipper::io_write(std::uint16_t a, std::uint8_t v) {
  if ((a & 0xFC00) == 0xD400) {  // the SID, repeated every 32 bytes through $D400-$D7FF
    const auto r = static_cast<std::size_t>(a & 0x1F);
    if (r < 25) {
      registers_[r] = v;
    }
    if (const auto path = interrupt_path()) {
      auto it = std::find_if(frame_groups_.begin(), frame_groups_.end(),
                             [&](const Group& g) { return g.path.front() == path->front(); });
      if (it == frame_groups_.end()) {
        frame_groups_.push_back({*path, 1});
      } else {
        it->path = common_prefix(it->path, *path);
        ++it->writes;
      }
      ++counts_.interrupt_writes;
    } else {
      ++counts_.other_writes;
    }
  } else if ((a & 0xFC3F) == 0xD01A) {  // the VIC-II's interrupt enable (its registers repeat every 64 bytes)
    vic_irq_enable_ = v;
  } else if ((a & 0xFF0F) == 0xDC04) {  // CIA1's timer A latch (every 16 bytes through $DC00-$DCFF)
    cia_latch_ = static_cast<std::uint16_t>((cia_latch_ & 0xFF00) | v);
  } else if ((a & 0xFF0F) == 0xDC05) {
    cia_latch_ = static_cast<std::uint16_t>((cia_latch_ & 0x00FF) | v << 8);
  }
}

// RAM used inside a routine the interrupt's handler called: noted by that routine's entry.
void SidRipper::ram_access(std::uint16_t a) {
  std::size_t k = stack_.size();
  for (std::size_t i = stack_.size(); i-- > 0;) {
    if (stack_[i].interrupt) {
      k = i;
      break;
    }
  }
  if (k >= stack_.size()) {
    return;  // outside the interrupt
  }
  const auto note = [&](std::uint16_t entry) {
    auto it = std::find_if(frame_used_.begin(), frame_used_.end(), [&](const auto& u) { return u.first == entry; });
    if (it == frame_used_.end()) {
      frame_used_.push_back({entry, {}});
      it = frame_used_.end() - 1;
    }
    it->second.pages.set(a >> 8);
    if (a < 0x800) {
      it->second.low.set(a);
    }
  };
  note(stack_[k].entry);  // the handler, with all it calls
  if (k + 1 < stack_.size()) {
    note(stack_[k + 1].entry);  // the routine it called
  }
}

void SidRipper::frame_done() {
  if (!frame_groups_.empty()) {
    const auto most = std::max_element(frame_groups_.begin(), frame_groups_.end(),
                                       [](const Group& a, const Group& b) { return a.writes < b.writes; });
    // the handler being followed, if it wrote this frame, else the one that wrote most
    auto chosen = most;
    if (!current_path_.empty()) {
      for (auto g = frame_groups_.begin(); g != frame_groups_.end(); ++g) {
        if (g->path.front() == current_path_.front()) {
          chosen = g;
        }
      }
    }
    frame_path_ = chosen->path;
    frame_wrote_ = true;
  }
  if (!current_path_.empty()) {
    if (frame_wrote_ && !frame_path_.empty() && play_of(frame_path_) == play_of(current_path_)) {
      quiet_frames_ = 0;
      if (const auto common = common_prefix(current_path_, frame_path_); !common.empty()) {
        current_path_ = common;
      }
      if (current_.registers.size() < log_frames) {
        if (current_.registers.size() == kLaterStart) {
          // the second start: as this frame began (the game's INIT and the first PLAYs behind it)
          current_.later_memory = previous_ram_;
          current_.later_registers = previous_registers_;
          current_.later_offset = current_.registers.size();
        }
        current_.registers.push_back(registers_);
        add_used(current_);
      }
    } else if (frame_wrote_ || ++quiet_frames_ > 50) {
      current_path_.clear();  // the tune has stopped, or another player took over
    }
    if (!current_path_.empty()) {
      current_.path = current_path_;
      current_.play = play_of(current_path_);
      if (!current_taken_ && current_.registers.size() >= settle_frames) {
        // a tune of its own, unless the same player was taken before with the same start
        const bool known = std::any_of(tunes_.begin(), tunes_.end(), [&](const RippedSid& t) {
          const auto n = std::min<std::size_t>({t.registers.size(), current_.registers.size(), 100});
          return t.play == current_.play &&
                 std::equal(t.registers.begin(), t.registers.begin() + static_cast<std::ptrdiff_t>(n),
                            current_.registers.begin(), same_registers);
        });
        current_taken_ = true;
        if (!known) {
          current_index_ = tunes_.size();
          tunes_.push_back(current_);
        } else {
          current_index_ = tunes_.size();  // (not kept)
        }
      } else if (current_taken_ && current_index_ < tunes_.size()) {
        auto& t = tunes_[current_index_];
        t.path = current_.path;
        t.play = current_.play;
        t.registers = current_.registers;
        t.later_memory = current_.later_memory;
        t.later_registers = current_.later_registers;
        t.later_offset = current_.later_offset;
        t.pages_used = current_.pages_used;
        t.irq_pages_used = current_.irq_pages_used;
        t.irq_low_used = current_.irq_low_used;
        t.low_used = current_.low_used;
      }
    }
  }
  if (current_path_.empty() && frame_wrote_ && !frame_path_.empty()) {
    // a tune starts: the memory as this frame began holds the player before its first call
    current_ = RippedSid{};
    current_path_ = frame_path_;
    current_.path = frame_path_;
    current_.play = play_of(frame_path_);
    current_.first_frame = session_.core().counters().frame;
    current_.memory = previous_ram_;
    current_.start_registers = previous_registers_;
    current_.raster = (vic_irq_enable_ & 1) != 0;
    current_.cia_timer = cia_latch_;
    if (auto* debug = session_.core().service<emu::Debuggable>()) {
      for (const auto& r : debug->registers()) {
        if (r.name == "$01") {
          current_.port = static_cast<std::uint8_t>(r.value);
        }
      }
    }
    current_.registers.push_back(registers_);
    add_used(current_);
    current_taken_ = false;
    quiet_frames_ = 0;
  }
  for (std::size_t i = 0; i < previous_ram_.size(); ++i) {
    previous_ram_[i] = ram_->peek(i);
  }
  previous_registers_ = registers_;
  frame_path_.clear();
  frame_groups_.clear();
  frame_wrote_ = false;
  frame_used_.clear();
}

// What the tune's player used this frame (the routine the handler called on the way to the SID).
void SidRipper::add_used(RippedSid& tune) const {
  for (const auto& [entry, used] : frame_used_) {
    if (entry == tune.play) {
      tune.pages_used |= used.pages;
      tune.low_used |= used.low;
    }
    if (!tune.path.empty() && entry == tune.path.front()) {
      tune.irq_pages_used |= used.pages;
      tune.irq_low_used |= used.low;
    }
  }
}

std::vector<std::uint8_t> make_psid(const RippedSid& tune, std::uint16_t play, const std::string& name,
                                    const std::string& author) {
  if (tune.memory.size() < 0x10000) {
    return {};
  }
  // the handler itself as PLAY: entered as the interrupt enters it, with what the whole interrupt used
  const bool handler = !tune.path.empty() && play == tune.path.front();
  const auto& pages = handler ? tune.irq_pages_used : tune.pages_used;
  const auto& low = handler ? tune.irq_low_used : tune.low_used;
  // the pages the player used, above the OS area
  int lo = -1, hi = -1;
  for (int p = 0x08; p < 0x100; ++p) {
    if (pages.test(static_cast<std::size_t>(p))) {
      lo = lo < 0 ? p : lo;
      hi = p;
    }
  }
  if (lo < 0 || (play >> 8) < 0x08) {
    return {};
  }
  // INIT: the zero page and OS-area bytes it used (but the stack, the interrupt vectors at $0314-$0319 and the
  // cassette buffer, where a player's driver lives), the SID's registers, and a CIA tune's timer
  std::vector<std::uint8_t> code;
  const auto lda = [&](int v) { code.insert(code.end(), {0xA9, static_cast<std::uint8_t>(v)}); };
  const auto sta = [&](int a) {
    if (a < 0x100) {
      code.insert(code.end(), {0x85, static_cast<std::uint8_t>(a)});
    } else {
      code.insert(code.end(), {0x8D, static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(a >> 8)});
    }
  };
  for (int a = 2; a < 0x800; ++a) {
    const bool skip = (a >= 0x100 && a < 0x200) || (a >= 0x314 && a < 0x31A) || (a >= 0x33C && a < 0x3FC);
    if (!skip && low.test(static_cast<std::size_t>(a))) {
      lda(tune.memory[static_cast<std::size_t>(a)]);
      sta(a);
    }
  }
  for (int r = 0; r < 25; ++r) {
    lda(tune.start_registers[static_cast<std::size_t>(r)]);
    sta(0xD400 + r);
  }
  if (!tune.raster) {
    // (a latch set before the ripper watched isn't known: the KERNAL's, which most CIA tunes keep)
    const int timer = tune.cia_timer != 0 ? tune.cia_timer : tune.ntsc ? 0x4295 : 0x4025;
    lda(timer & 0xFF);
    sta(0xDC04);
    lda(timer >> 8);
    sta(0xDC05);
  }
  code.push_back(0x60);  // RTS
  const auto play_at = code.size();
  // PLAY: the player, with the game's memory configuration
  if (handler) {
    // as the interrupt enters it: the return and the flags pushed, so its RTI comes back here
    code.insert(code.end(), {0xA9, 0, 0x48, 0xA9, 0, 0x48, 0x08});  // LDA #>back : PHA : LDA #<back : PHA : PHP
    lda(tune.port);
    sta(0x0001);
    code.insert(code.end(), {0x4C, static_cast<std::uint8_t>(play), static_cast<std::uint8_t>(play >> 8)});  // JMP
  } else {
    lda(tune.port);
    sta(0x0001);
    code.insert(code.end(), {0x20, static_cast<std::uint8_t>(play), static_cast<std::uint8_t>(play >> 8)});
  }
  const auto back_at = code.size();
  lda(0x37);
  sta(0x0001);
  code.push_back(0x60);
  // a run of pages the player didn't use, next to its range if it can be, in RAM both as the jukebox banks for it and
  // once PLAY has set the game's $01: $0800-$9FFF and $C000-$CFFF always; under BASIC ($A000) if the game's
  // configuration has it out, under the KERNAL ($E000) if that has; never the I/O area
  const int need = static_cast<int>((code.size() + 0xFF) / 0x100);
  const bool basic_out = (tune.port & 3) != 3, kernal_out = (tune.port & 2) == 0;
  const auto ram_page = [&](int p) {
    return (p >= 0x08 && p < 0xA0) || (p >= 0xC0 && p < 0xD0) || (p >= 0xA0 && p < 0xC0 && basic_out) ||
           (p >= 0xE0 && p < 0x100 && kernal_out);
  };
  const auto free_run = [&](int at) {
    for (int p = at; p < at + need; ++p) {
      if (!ram_page(p) || pages.test(static_cast<std::size_t>(p))) {
        return false;
      }
    }
    return true;
  };
  int stub = -1;
  for (const int candidate : {hi + 1, lo - need}) {
    if (free_run(candidate)) {
      stub = candidate;
      break;
    }
  }
  for (int p = lo; stub < 0 && p <= hi; ++p) {
    if (free_run(p)) {
      stub = p;
    }
  }
  for (int p = 0x08; stub < 0 && p < 0x100; ++p) {  // anywhere, the PSID's range growing to take it in
    if (free_run(p)) {
      stub = p;
    }
  }
  if (stub < 0) {
    return {};
  }
  const int first = std::min(lo, stub), last = std::max(hi, stub + need - 1);
  cores::sid::SidFile f;
  f.version = 2;
  f.load = static_cast<std::uint16_t>(first << 8);
  f.data.assign(tune.memory.begin() + (first << 8), tune.memory.begin() + ((last + 1) << 8));
  if (handler) {
    // the return address the stub pushes: `back`, in the stub's page
    const int back = (stub << 8) + static_cast<int>(back_at);
    code[play_at + 1] = static_cast<std::uint8_t>(back >> 8);
    code[play_at + 4] = static_cast<std::uint8_t>(back);
  }
  std::copy(code.begin(), code.end(), f.data.begin() + ((stub - first) << 8));
  f.init = static_cast<std::uint16_t>(stub << 8);
  f.play = static_cast<std::uint16_t>((stub << 8) + static_cast<int>(play_at));
  f.songs = 1;
  f.start_song = 1;
  f.speed = tune.raster ? 0 : 1;
  f.name = name;
  f.author = author;
  f.released = "(ripped by Vitrine)";
  f.clock = tune.ntsc ? 2 : 1;
  f.model = tune.mos8580 ? 2 : 1;
  return cores::sid::write_psid(f);
}

namespace {

// The share of the game's frames the PSID's playback reproduces, the playback allowed to start up to `max_shift`
// frames later.
double playback_match(const RippedSid& tune, const std::vector<std::uint8_t>& psid, const host::SessionOptions& options) {
  const auto* factory = cores::find_core("jukebox");
  if (factory == nullptr) {
    return 0;
  }
  host::Session s(*factory, emu::SettingsValues(factory->sync_schema()), emu::SettingsValues(factory->settings_schema()), options);
  s.insert_media(0, psid, "check.sid");
  auto* domains = s.core().service<emu::MemoryDomains>();
  auto* regs = domains != nullptr ? domains->find("SID registers") : nullptr;
  if (regs == nullptr) {
    return 0;
  }
  constexpr std::size_t kMaxShift = 100;
  std::vector<std::array<std::uint8_t, 25>> got;
  emu::RunFlags quiet;
  quiet.render_video = false;
  quiet.render_audio = false;
  const auto idle = s.make_input();
  for (std::size_t i = 0; i < tune.registers.size() + kMaxShift; ++i) {
    s.run_frame(idle, quiet);
    std::array<std::uint8_t, 25> r{};
    for (std::size_t k = 0; k < 25; ++k) {
      r[k] = regs->peek(k);
    }
    got.push_back(r);
  }
  // a frame matches if the playback has it within a frame of its place: the jukebox's PLAY drifts against the frame's
  // end (its timer runs a cycle short of a frame), so a register snapshot may land a frame early or late
  // (the playback may also run a few frames ahead: its first PLAY can come in the frame INIT runs)
  const auto at = [&](std::ptrdiff_t j) -> const std::array<std::uint8_t, 25>* {
    return j >= 0 && static_cast<std::size_t>(j) < got.size() ? &got[static_cast<std::size_t>(j)] : nullptr;
  };
  double best = 0;
  for (std::ptrdiff_t shift = -8; shift < static_cast<std::ptrdiff_t>(kMaxShift); ++shift) {
    std::size_t same = 0;
    for (std::size_t i = 0; i < tune.registers.size(); ++i) {
      const auto j = static_cast<std::ptrdiff_t>(i) + shift;
      bool hit = false;
      for (const auto d : {0, -1, 1}) {
        const auto* g = at(j + d);
        hit = hit || (g != nullptr && same_registers(tune.registers[i], *g));
      }
      same += hit ? 1 : 0;
    }
    best = std::max(best, static_cast<double>(same) / static_cast<double>(tune.registers.size()));
  }
  return best;
}

} // namespace

namespace {

// Each routine on the path below the handler as PLAY, outermost first: the best.
void best_play(RippedSid& tune, const std::string& name, const host::SessionOptions& jukebox_session) {
  // each routine below the handler, outermost first; then the handler itself (unless it is the KERNAL's entry, whose
  // way on is the game's handler through $0314: the routine below it is the game's)
  std::vector<std::uint16_t> candidates(tune.path.begin() + (tune.path.empty() ? 0 : 1), tune.path.end());
  if (!tune.path.empty() && tune.path.front() < 0xE000) {
    candidates.push_back(tune.path.front());
  }
  for (const auto play : candidates) {
    if (tune.match > 0.98) {
      break;
    }
    auto psid = make_psid(tune, play, name);
    if (psid.empty()) {
      continue;
    }
    const double match = playback_match(tune, psid, jukebox_session);
    if (match > tune.match || tune.psid.empty()) {
      tune.match = match;
      tune.play = play;
      tune.psid = std::move(psid);
    }
  }
}

} // namespace

void verify(RippedSid& tune, const std::string& name, const host::SessionOptions& jukebox_session) {
  tune.verified = true;
  tune.match = 0;
  if (tune.registers.empty()) {
    return;
  }
  best_play(tune, name, jukebox_session);
  // the second start, if the first doesn't play back
  if (tune.match < 0.9 && !tune.later_memory.empty() && tune.later_offset < tune.registers.size()) {
    RippedSid later = tune;
    later.memory = tune.later_memory;
    later.start_registers = tune.later_registers;
    later.registers.erase(later.registers.begin(), later.registers.begin() + static_cast<std::ptrdiff_t>(tune.later_offset));
    later.first_frame = tune.first_frame + tune.later_offset;
    later.match = 0;
    later.psid.clear();
    best_play(later, name, jukebox_session);
    if (later.match > tune.match) {
      later.later_memory.clear();
      tune = std::move(later);
    }
  }
}

namespace {

std::string lower_ext(const std::string& name) {
  auto ext = std::filesystem::path(name).extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

// The C64's media kinds, for reading a zip's entries the C64 would take (is_c64_path).
class C64Extensions final : public emu::MediaBay {
public:
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t, std::vector<std::uint8_t>, std::string) override { return 0; }
  void select(std::size_t, std::optional<std::size_t>) override {}
  void remove(std::size_t, std::size_t) override {}
  [[nodiscard]] std::vector<std::string> queue(std::size_t) const override { return {}; }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t) const override { return std::nullopt; }

private:
  std::vector<emu::MediaSlot> slots_{{"tape", "Tape", {"tap", "prg", "t64", "p00"}},
                                     {"drive8", "Drive 8", {"d64", "g64", "d71", "g71", "d81", "nib", "nbz", "p64"}},
                                     {"cartridge", "Cartridge", {"crt"}}};
};

} // namespace

bool is_c64_medium(const std::string& name, std::span<const std::uint8_t> data) {
  const auto ext = lower_ext(name);
  for (const char* e : {".d64", ".g64", ".d71", ".g71", ".d81", ".nib", ".nbz", ".p64", ".prg", ".p00", ".t64", ".crt"}) {
    if (ext == e) {
      return true;
    }
  }
  return ext == ".tap" && devices::is_c64_tap(data);
}

bool is_c64_path(const std::filesystem::path& file) {
  if (!host::is_archive(file)) {
    const auto ext = lower_ext(file.filename().string());
    if (ext != ".tap") {
      return is_c64_medium(file.filename().string(), {});
    }
    const auto bytes = host::read_media_path(file.string());
    return bytes && devices::is_c64_tap(*bytes);
  }
  const C64Extensions bay;
  for (std::size_t slot = 0; slot < bay.slots().size(); ++slot) {
    try {
      for (const auto& f : host::read_media_files(file, bay, slot)) {
        if (is_c64_medium(f.name, f.data)) {
          return true;
        }
      }
    } catch (const std::exception&) {
      // none of this kind in it
    }
  }
  return false;
}

std::vector<RippedSid> rip_c64_media(const std::filesystem::path& file, const SidRipOptions& options) {
  const C64Extensions kinds;
  const auto slot = host::media_slot_for(file, kinds);
  if (!slot) {
    throw std::runtime_error(file.filename().string() + ": not a medium the C64 takes");
  }
  std::vector<NamedMedium> media;
  for (auto& f : host::read_media_files(file, kinds, *slot)) {
    media.push_back({std::move(f.name), std::move(f.data)});
  }
  const auto stem = file.stem().u8string();
  return rip_c64_images(std::move(media), options, std::string(stem.begin(), stem.end()));
}

std::vector<RippedSid> rip_c64_images(std::vector<NamedMedium> media, const SidRipOptions& options,
                                      const std::string& game_name) {
  if (media.empty()) {
    throw std::runtime_error("nothing to play");
  }
  const auto* factory = cores::find_core("c64");
  if (factory == nullptr) {
    throw std::runtime_error("no C64 core");
  }
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", options.model);
  sync.set("rom_set", std::string("Commodore"));
  host::Session session(*factory, sync, emu::SettingsValues(factory->settings_schema()), options.session);
  auto* bay = session.core().service<emu::MediaBay>();
  if (bay == nullptr) {
    throw std::runtime_error("the C64 has no media slots");
  }
  // each in the slot that takes it: the first there inserted, the rest queued behind it
  std::vector<bool> filled(bay->slots().size(), false);
  const auto stem = std::filesystem::path(media.front().name).stem().u8string();
  const std::string game = !game_name.empty() ? game_name : std::string(stem.begin(), stem.end());
  for (auto& m : media) {
    const auto slot = host::media_slot_for(m.name, *bay);
    if (!slot) {
      throw std::runtime_error(m.name + ": not a medium the C64 takes");
    }
    if (!filled[*slot]) {
      session.insert_media(*slot, std::move(m.data), m.name);
      filled[*slot] = true;
    } else {
      session.add_media(*slot, std::move(m.data), m.name);
    }
  }
  SidRipper ripper(session);
  emu::RunFlags quiet;
  quiet.render_video = false;
  quiet.render_audio = false;
  const auto idle = session.make_input();
  // while nothing sounds, keys tried in turn (a crack's intro, a title waiting for fire): one every 10 seconds of
  // quiet after the first minute, held for a few frames; never while it loads (the drive's light or the datasette's
  // motor on), which a key can upset (Commando's disk stops loading)
  const auto* light = session.core().service<emu::DriveLight>();
  static constexpr std::array<const char*, 5> kKeys = {"Key Space", "P2 Button", "Key Return", "Key F1", "Key 1"};
  std::size_t next_key = 0;
  std::uint64_t quiet_since = 0, last_writes = 0;
  for (std::uint32_t frame = 0; frame < options.max_frames; ++frame) {
    if (options.cancel != nullptr && options.cancel->load()) {
      break;
    }
    const auto writes = ripper.counts().interrupt_writes + ripper.counts().other_writes;
    if (writes != last_writes || (light != nullptr && light->light_on())) {
      quiet_since = frame;
      last_writes = writes;
    }
    const bool nudge = ripper.tunes().empty() && frame >= 50 * 60 && frame - quiet_since >= 50 * 10 &&
                       (frame - quiet_since) % (50 * 10) < 5;
    if (nudge) {
      auto in = session.make_input();
      if (const auto b = session.controller().find_button(kKeys[next_key % kKeys.size()])) {
        in.set_pressed(*b, true);
      }
      session.run_frame(in, quiet);
      if ((frame - quiet_since) % (50 * 10) == 4) {
        ++next_key;
      }
    } else {
      session.run_frame(idle, quiet);
    }
    ripper.frame_done();
    const auto& found = ripper.tunes();
    if (options.stop_after != 0 && found.size() >= options.stop_after && found.back().registers.size() >= ripper.log_frames) {
      break;
    }
    if (options.on_frames && frame % 25 == 24) {
      options.on_frames(frame + 1, found.size());
    }
    if (options.progress && frame % 500 == 499) {
      options.progress(std::to_string(frame + 1) + " frames, " + std::to_string(found.size()) + " tunes");
    }
  }
  if (options.counts) {
    const auto& c = ripper.counts();
    options.counts(c.interrupt_writes, c.other_writes, c.interrupts);
  }
  auto tunes = ripper.tunes();
  const bool ntsc = options.model.find("Ntsc") != std::string::npos;
  for (std::size_t i = 0; i < tunes.size(); ++i) {
    tunes[i].ntsc = ntsc;
    tunes[i].source = game;
    if (options.progress) {
      options.progress("checking tune " + std::to_string(i + 1));
    }
    verify(tunes[i], game + (tunes.size() > 1 ? " " + std::to_string(i + 1) : ""), options.jukebox_session);
  }
  return tunes;
}

} // namespace vitrine::jukebox
