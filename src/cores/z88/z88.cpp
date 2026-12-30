// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Cambridge Z88 (1988), Clive Sinclair's A4 notebook computer: a CMOS Z80 at 3.2768 MHz and a gate array, Blink,
// that does everything else. 4M of memory in banks of 16K, of which the processor sees four:
//
//   banks 00-1F   the system's ROM, 128K
//   banks 20-3F   the RAM inside
//   banks 40-7F   the card in slot 1; 80-BF slot 2; C0-FF slot 3, the one that can program EPROMs
//
//   &0000-1FFF    the first 8K of bank 00 (after a reset) or of bank 20
//   &2000-3FFF    either half of an even bank, chosen by bit 0 of its number
//   &4000, &8000, &C000  any bank
//
// Written from the Z88 Developers' Notes. See docs/z88.md.

#include "cores/z88/z88.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/z88/blink.h"
#include "cores/z88/card.h"
#include "cores/z88/card_slot.h"
#include "cores/z88/imp_export.h"
#include "cores/z88/keyboard.h"
#include "cores/z88/lcd.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kFramesPerSecond = 50; // every second picture the LCD draws
constexpr int kFrameCycles = z88::kClockHz / kFramesPerSecond;

constexpr std::size_t kRomSize = 128 * 1024;
constexpr int kRamBank = 0x20;
constexpr int kInternalBanks = 0x20; // the ROM's and the RAM's
constexpr int kSlotBanks = 0x40;
constexpr int kSlots = 3;
constexpr std::uint32_t kSlotMask = 0xFFFFF;
constexpr int kProgrammingSlot = 3;

// How long the flap stays open to change a card.
constexpr int kFlapFrames = kFramesPerSecond / 2;

struct SystemRom {
  const char* id; // the setting's value
  const char* firmware;
  const char* label;
  const char* sha1;
  z88::Country country;
};
constexpr SystemRom kSystems[] = {
    {"4.0", "z88.oz400", "OZ 4.0, British", "23c63ceced72d0a9031cba08d2ebc72ca336921d", z88::Country::British},
    {"3.0", "z88.oz300", "OZ 3.0, British", "ceb688025b79454cf229cae4dbd0449df2747f79", z88::Country::British},
    {"2.2", "z88.oz220", "OZ 2.2, British", "5d89e8d98d2cc0acb8cd42dbfca601b7bd09c51e", z88::Country::British},
    {"3.21dk", "z88.oz321dk", "OZ 3.21, Danish", "7b0d44af2688d0fe47667e0424860aafa0948dae", z88::Country::Norwegian},
    {"4.01fi", "z88.oz401fi", "OZ 4.01, Finnish", "bf8d3e083f1959e5a0d7e9c8d2ad0c14abd46381", z88::Country::Swedish},
    {"3.26fr", "z88.oz326fr", "OZ 3.26, French", "6e4c590f40f5b14d66e6559807f538fb5fa91474", z88::Country::French},
    {"3.18de", "z88.oz318de", "OZ 3.18, German", "5acbfa324e2a6582ffd1af5f2e28086318d2ed27", z88::Country::German},
    {"3.23it", "z88.oz323it", "OZ 3.23, Italian", "29bda04ae803f2dff6357d81b3894db669d12dbf", z88::Country::Italian},
    {"2.60no", "z88.oz260no", "OZ 2.60, Norwegian", "b68b8f5bb1f69fe7a24897933b1464dc79e96d80",
     z88::Country::Norwegian},
    {"3.19es", "z88.oz319es", "OZ 3.19, Spanish", "a99a7581f47a032e1ec3b4f534c06f00f67647df", z88::Country::Spanish},
    {"2.50se", "z88.oz250se", "OZ 2.50, Swedish", "3825eee346b692b16215a500250cc0c76d2d8f0b", z88::Country::Swedish},
    {"3.13ch", "z88.oz313ch", "OZ 3.13, Swiss", "c2276a12d457f01a8fd2e2ac238aff2b5c3559d8", z88::Country::Swiss},
    {"3.17tr", "z88.oz317tr", "OZ 3.17, Turkish", "8d76e94f43846c736bf257d15d531c2df1e20fae", z88::Country::Turkish},
};

const SystemRom& find_system(const std::string& id) {
  const auto* it = std::find_if(std::begin(kSystems), std::end(kSystems), [&](const auto& rom) { return rom.id == id; });
  if (it == std::end(kSystems)) {
    throw std::runtime_error("Z88: no such system: " + id);
  }
  return *it;
}

const char* const kCardSettings[kSlots] = {"slot1", "slot2", "slot3"};

class Z88;

struct Link {
  Z88* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Z88 final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
  friend struct Link;

public:
  explicit Z88(const CoreCreateParams& params)
      : MachineBase("Cambridge Z88", z88::kClockHz, kFrameCycles), cpu_(Link{this}),
        blink_({[this](std::uint8_t rows) { return keyboard_.columns(rows); },
                [this](bool level) { beeper_.set_level(synth_, sound_time(), level); },
                [this](std::uint8_t value) { byte_sent(value); }}),
        keyboard_(controller_, find_system(params.sync_settings.get_string("oz")).country),
        slot1_(card_slot(1), [this](bool restored) { card_changed(1, restored); }),
        slot2_(card_slot(2), [this](bool restored) { card_changed(2, restored); }),
        slot3_(card_slot(3), [this](bool restored) { card_changed(3, restored); }),
        import_slot_(
            {"serial", "Serial port (Imp-Export)", {"txt", "bas", "pdd", "pd", "cli"}, true},
            [](std::span<const std::uint8_t>, const std::string&) {},
            [this](std::span<const std::uint8_t> file, const std::string& name, bool) { import_.insert(file, name); }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto& system = find_system(sync.get_string("oz"));
    auto rom = params.firmware ? params.firmware(system.firmware) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error(std::string("The Z88 needs its firmware (") + system.firmware +
                               "): see the firmware manager.");
    }
    rom_ = std::move(*rom);
    const std::string kilobytes = sync.get_string("ram");
    ram_.assign(static_cast<std::size_t>(std::stoi(kilobytes)) * 1024, 0);
    save_name_ = "Z88-" + sync.get_string("oz") + "-" + kilobytes;
    for (int slot = 1; slot <= kSlots; ++slot) {
      const std::string card = sync.get_string(kCardSettings[slot - 1]);
      save_name_ += "-" + card;
      if (card != "none") {
        fitted(slot) = z88::Card::from_setting(card);
      }
    }
    sent_.reserve(kSentRoom);

    flap_button_ = controller_.add_button("Card Flap", "Cards");
    add_power_buttons();
    // Slot 3 first: any program runs there, and only there can its EPROM be written.
    bay_.attach(slot3_);
    bay_.attach(slot2_);
    bay_.attach(slot1_);
    bay_.attach(import_slot_);

    map_memory();
    offer_services();
    put_settings(params.settings);
    blink_.set_clear_to_send(true);
    blink_.set_carrier(true);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    sent_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    if (flap_left_ > 0) {
      --flap_left_;
    }
    blink_.set_flap(flap_left_ > 0 || input.pressed(flap_button_));
    wait_for_keys();
    while (frame_cycle_ < kFrameCycles) {
      step();
    }
    wait_for_keys();
    lcd_.draw(blink_, banks_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {lcd_.pixels(),          z88::Lcd::kFullWidth,  z88::Lcd::kFullHeight, z88::Lcd::kFullWidth,
            z88::Lcd::kFullWidth, z88::Lcd::kFullHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("z88", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync("wait", wait_);
      archive.sync("flap_left", flap_left_);
      cpu_.sync_state(archive);
      blink_.sync_state(archive);
      beeper_.sync_state(archive);
      for (auto& card : fitted_) {
        if (card) {
          card->sync_state(archive, "fitted");
        }
      }
      slot1_.sync_state(archive);
      slot2_.sync_state(archive);
      slot3_.sync_state(archive);
      import_slot_.sync_state(archive);
      import_.sync_state(archive);
    });
    if (archive.is_reading()) {
      map_memory();
    }
  }

private:
  static constexpr std::size_t kSentRoom = 4096; // more than a frame's bytes at 38400 baud

  static MediaSlot card_slot(int number) {
    const std::string digit = std::to_string(number);
    return {"slot" + digit, "Card slot " + digit, {"epr", "63", "bin", "rom"}, true};
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
  }

  // ---- power and reset ----
  // The batteries out and in again: the memory and the clock start afresh.
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    for (int slot = 1; slot <= kSlots; ++slot) {
      if (z88::Card* card = card_in(slot)) {
        card->lose_power();
      }
    }
    import_.rewind();
    blink_.power_on();
    reset_line();
  }

  // The button in the hole on the left. The system then keeps its files, unless the flap is open.
  void reset_line() override {
    wait_ = 0;
    blink_.reset();
    cpu_.ResetLine();
  }

  // ---- the clock ----
  void step() {
    blink_.tick();
    if (import_.sending()) {
      import_.tick(blink_);
    }
    cpu_.FlagI = blink_.interrupt();
    if (wait_ > 0) {
      --wait_;
    } else if (!reset_held_ && blink_.power() == z88::Blink::Power::Awake) {
      cpu_.ExecuteOne();
      if (cpu_.halted) {
        blink_.enter_coma(static_cast<std::uint8_t>(cpu_.Regs[Cpu::I]));
      }
    }
    advance_clock(1);
  }

  // A stopped machine still watches its keys.
  void wait_for_keys() {
    if (blink_.power() != z88::Blink::Power::Awake) {
      polled_ = true;
      blink_.keys_moved();
    }
  }

  // ---- cards ----
  [[nodiscard]] std::optional<z88::Card>& fitted(int slot) { return fitted_[static_cast<std::size_t>(slot - 1)]; }
  [[nodiscard]] z88::CardSlot& inserted(int slot) {
    if (slot == 1) {
      return slot1_;
    }
    return slot == 2 ? slot2_ : slot3_;
  }
  // The card from a file, or else the one the settings put there.
  [[nodiscard]] z88::Card* card_in(int slot) {
    if (z88::Card* card = inserted(slot).card()) {
      return card;
    }
    auto& own = fitted(slot);
    return own ? &*own : nullptr;
  }

  void card_changed(int slot, bool restored) {
    if (!restored) {
      // Out of the machine, a RAM card forgets.
      auto& own = fitted(slot);
      if (own && inserted(slot).card() != nullptr) {
        own->lose_power();
      }
      if (clock_ > 0) {
        flap_left_ = kFlapFrames;
      }
    }
    map_memory();
  }

  void map_memory() {
    for (int bank = 0; bank < kInternalBanks; ++bank) {
      const std::size_t offset = static_cast<std::size_t>(bank) * z88::kBankSize;
      banks_[static_cast<std::size_t>(bank)] = rom_.data() + offset % rom_.size();
      banks_[static_cast<std::size_t>(kRamBank + bank)] = ram_.data() + offset % ram_.size();
    }
    for (int slot = 1; slot <= kSlots; ++slot) {
      const z88::Card* card = card_in(slot);
      cards_[static_cast<std::size_t>(slot)] = card_in(slot);
      for (int bank = 0; bank < kSlotBanks; ++bank) {
        const std::size_t offset = static_cast<std::size_t>(bank) * z88::kBankSize;
        banks_[static_cast<std::size_t>(slot * kSlotBanks + bank)] =
            card != nullptr ? card->data() + offset % card->size() : nullptr;
      }
    }
  }

  // ---- memory ----
  // The 22 bits Blink puts on the memory's address lines.
  [[nodiscard]] std::uint32_t physical(std::uint16_t address) const {
    std::uint32_t offset = address & 0x3FFFu;
    std::uint32_t bank = 0;
    if (address < 0x2000) {
      bank = blink_.ram_at_zero() ? static_cast<std::uint32_t>(kRamBank) : 0;
    } else {
      bank = blink_.bank(address >> 14);
      if (address < 0x4000) {
        offset = (offset & 0x1FFF) | ((bank & 1) << 13);
        bank &= 0xFE;
      }
    }
    return (bank << 14) | offset;
  }

  [[nodiscard]] static bool is_flash(const z88::Card& card) {
    return card.kind() == z88::Card::Kind::IntelFlash || card.kind() == z88::Card::Kind::AmdFlash;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const std::uint32_t at = physical(address);
    const std::uint8_t* bank = banks_[at >> 14];
    return bank != nullptr ? bank[at & 0x3FFF] : 0xFF;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    const std::uint32_t at = physical(address);
    z88::Card* card = cards_[at >> 20];
    if (card != nullptr && is_flash(*card)) {
      return card->read(at & kSlotMask, clock_);
    }
    const std::uint8_t* bank = banks_[at >> 14];
    return bank != nullptr ? bank[at & 0x3FFF] : 0xFF;
  }

  void write_ram(std::uint32_t at, std::uint8_t value) {
    if ((at >> 14) >= static_cast<std::uint32_t>(kRamBank)) {
      ram_[(at - (static_cast<std::uint32_t>(kRamBank) << 14)) & (ram_.size() - 1)] = value;
    }
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    const std::uint32_t at = physical(address);
    const std::uint32_t slot = at >> 20;
    if (slot == 0) {
      write_ram(at, value);
    } else if (cards_[slot] != nullptr) {
      cards_[slot]->poke(at & kSlotMask, value);
    }
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    const std::uint32_t at = physical(address);
    const auto slot = static_cast<int>(at >> 20);
    if (slot == 0) {
      write_ram(at, value);
      return;
    }
    z88::Card* card = cards_[static_cast<std::size_t>(slot)];
    if (slot == kProgrammingSlot && blink_.programming()) {
      // Blink holds the processor while it gives the EPROM its pulse.
      wait_ += blink_.program_cycles();
      if (card != nullptr) {
        card->program(at & kSlotMask, value, blink_.program_signals());
      }
    } else if (card != nullptr) {
      card->write(at & kSlotMask, value, slot == kProgrammingSlot && blink_.vpp(), clock_);
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    constexpr std::uint8_t kKeyboardPort = 0xB2;
    if ((port & 0xFF) == kKeyboardPort) {
      polled_ = true;
    }
    return blink_.read(port);
  }

  void byte_sent(std::uint8_t value) {
    if (!import_.heard(value) && sent_.size() < kSentRoom) {
      sent_.push_back(value);
    }
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"z88"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return sent_; }

  // What the batteries keep: the clock, the RAM inside, and the cards the settings put in the slots.
  [[nodiscard]] std::string save_ram_name() const override { return save_name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    const auto& counters = blink_.clock_counters();
    std::vector<std::uint8_t> kept(counters.begin(), counters.end());
    kept.insert(kept.end(), ram_.begin(), ram_.end());
    for (const auto& card : fitted_) {
      if (card) {
        kept.insert(kept.end(), card->data(), card->data() + card->size());
      }
    }
    return kept;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    std::size_t size = z88::Blink::kClockBytes + ram_.size();
    for (const auto& card : fitted_) {
      size += card ? card->size() : 0;
    }
    if (data.size() != size) {
      power_on();
      return;
    }
    z88::Blink::ClockCounters counters{};
    std::copy_n(data.begin(), counters.size(), counters.begin());
    blink_.set_clock_counters(counters);
    data = data.subspan(counters.size());
    std::copy_n(data.begin(), ram_.size(), ram_.begin());
    data = data.subspan(ram_.size());
    for (auto& card : fitted_) {
      if (card) {
        card->restore(data.first(card->size()));
        data = data.subspan(card->size());
      }
    }
  }

  Cpu cpu_;
  z88::Blink blink_;
  z88::Keyboard keyboard_;
  z88::Lcd lcd_;
  z88::CardSlot slot1_;
  z88::CardSlot slot2_;
  z88::CardSlot slot3_;
  z88::ImpExport import_;
  ImageSlot import_slot_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"speaker"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::optional<z88::Card>, kSlots> fitted_; // the cards the settings chose
  std::array<z88::Card*, kSlots + 1> cards_{};          // those in the slots now; 0 is the inside
  z88::BankMap banks_{};
  std::vector<std::uint8_t> sent_; // by the serial port, this frame
  std::string save_name_;
  std::size_t flap_button_ = 0;
  int flap_left_ = 0; // frames until the flap closes
  int wait_ = 0;      // cycles Blink still holds the processor

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->blink_.write(port, value);
}

class Z88Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"z88", "Cambridge Z88", "With a 128K RAM card in slot 1, as most programs want it.", {}},
        {"z88-32k",
         "Cambridge Z88 as sold",
         "The 32K inside and OZ 2.2, and nothing in the slots.",
         {{"oz", std::string("2.2")}, {"slot1", std::string("none")}}},
        {"z88-full",
         "Cambridge Z88 with 512K inside and a file card",
         "The RAM upgrade that OZ 4.0 supports, a RAM card, and an EPROM in slot 3 for the Filer to save on.",
         {{"ram", std::string("512")}, {"slot3", std::string("eprom128")}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"z88",
                                "",
                                "Z88",
                                "Cambridge Z88",
                                "Vitrine contributors",
                                "Sir Clive Sinclair's A4-sized portable computer, with an eight-line display, three "
                                "card slots, and the PipeDream word processor and spreadsheet, BBC BASIC and a diary "
                                "in ROM. Press both Shift keys to turn it on and off.",
                                "Cambridge Computer",
                                1988};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Light; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Z80 (CMOS), 3.28 MHz", "NEC uPD65031 \"Blink\", 640x64 LCD with a grey level", "beeper",
         "32K, up to 3.5M", "RAM, EPROM and flash cards"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", "Z88", {{"Z88", "Cambridge Z88 (1988)"}});
      std::vector<SettingOption> systems;
      for (const auto& rom : kSystems) {
        systems.push_back({rom.id, rom.label});
      }
      schema.add_enum("oz", "System ROM", "The version of OZ, each country's with its own keyboard.", "4.0",
                      std::move(systems));
      schema.add_enum("ram", "RAM inside", "Machines were upgraded to 128K or 512K. More than 128K needs OZ 4.", "32",
                      {{"32", "32K"}, {"128", "128K"}, {"512", "512K"}});
      schema.group("Cards");
      const std::vector<SettingOption> cards = {{"none", "Empty"},
                                                {"ram32", "RAM, 32K"},
                                                {"ram128", "RAM, 128K"},
                                                {"ram512", "RAM, 512K"},
                                                {"ram1024", "RAM, 1M"},
                                                {"eprom32", "Blank EPROM, 32K"},
                                                {"eprom128", "Blank EPROM, 128K"},
                                                {"eprom256", "Blank EPROM, 256K"},
                                                {"flash1024", "Blank flash (Intel), 1M"},
                                                {"amd512", "Blank flash (AMD), 512K"}};
      schema.add_enum("slot1", "Slot 1", "128K of RAM or more here makes an expanded machine: larger BASIC, wider map.",
                      "ram128", cards);
      schema.add_enum("slot2", "Slot 2", "A card inserted from a file takes the place of the one chosen here.", "none",
                      cards);
      schema.add_enum("slot3", "Slot 3", "The slot in which the Filer can write to EPROMs and flash cards.", "none",
                      cards);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The loudspeaker.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& rom : kSystems) {
        list.push_back({rom.firmware, std::string("Z88: ") + rom.label, false, {{rom.sha1, kRomSize, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return z88::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Z88>(params); }
};

} // namespace

const emu::CoreFactory& z88_factory() {
  static const Z88Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
