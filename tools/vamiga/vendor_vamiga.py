# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
#
# Vendors vAmiga's emulation (github.com/dirkwhoffmann/vAmiga, Core/, MPL-2.0) into src/cores/amiga/vamiga:
#   1. copies Core/, leaving out the parts Vitrine does not use (RetroShell, the remote servers, the headless app, the
#      public facade, httplib) but keeping their *Types.h headers, which the rest of the code names;
#   2. prepends an SPDX line and a provenance line to every vAmiga source file;
#   3. applies Vitrine's edits (PATCHES below), each marked in the code with "Vitrine:";
#   4. writes vamiga.cmake (the vitrine_vamiga library).
# Usage: python tools/vamiga/vendor_vamiga.py <path to a vAmiga checkout> <commit>
import pathlib, shutil, sys

SRC = pathlib.Path(sys.argv[1]) / "Core"
COMMIT = sys.argv[2]
DST = pathlib.Path(__file__).resolve().parents[2] / "src/cores/amiga/vamiga"
DROPPED_DIRS = {"RemoteServers", "RetroShell", "ThirdParty"}  # top level of Core/
KEEP_FROM_DROPPED = lambda rel: rel.parts[0] in ("RemoteServers", "RetroShell") and rel.name.endswith("Types.h")
DROPPED_FILES = {"Headless.cpp", "Headless.h", "VAmiga.cpp", "VAmiga.h", "httplib.h",
                 "CMakeLists.txt"}
UNBUILT_SOURCES = {"rvlib/ThirdParty/xdms/_old_pfile.c", "rvlib/ThirdParty/xdms/xdms.c"}
SOURCE_SUFFIXES = (".h", ".hpp", ".cpp", ".c", ".inl")

INCLUDE_DIRS = [  # vAmiga's own include path (its CMake files), less the folders left out
    ".",
    "Infrastructure",
    "Components",
    "Components/Agnus",
    "Components/Agnus/Sequencer",
    "Components/Agnus/Copper",
    "Components/Agnus/Blitter",
    "Components/Agnus/XRay",
    "Components/CPU",
    "Components/CPU/Moira",
    "Components/CIA",
    "Components/Denise",
    "Components/Memory",
    "Components/Motherboard",
    "Components/Motherboard/FatGary",
    "Components/Motherboard/Gayle",
    "Components/Motherboard/IDEController",
    "Components/Motherboard/Ramsey",
    "Components/Motherboard/SuperDMAC",
    "Components/Paula",
    "Components/Paula/Audio",
    "Components/Paula/DiskController",
    "Components/Paula/UART",
    "Components/RTC",
    "Components/Zorro",
    "Media",
    "Media/Rom",
    "Misc",
    "Misc/LogicAnalyzer",
    "Misc/OSDebugger",
    "Misc/RegressionTester",
    "Peripherals",
    "Peripherals/Drive",
    "Peripherals/Mouse",
    "Peripherals/Joystick",
    "Peripherals/Keyboard",
    "Peripherals/Monitor",
    "Ports",
    "RemoteServers",  # its *Types.h only
    "RetroShell",     # its *Types.h only
    "utlib/include",
    "utlib/thirdparty",
    "rvlib",
    "rvlib/utlib",
    "rvlib/Devices",
    "rvlib/Images",
    "rvlib/Images/ADF",
    "rvlib/Images/D64",
    "rvlib/Images/DMS",
    "rvlib/Images/EADF",
    "rvlib/Images/Encoders",
    "rvlib/Images/EXE",
    "rvlib/Images/HDF",
    "rvlib/Images/IMG",
    "rvlib/Images/ST",
    "rvlib/Images/SVM",
    "rvlib/FileSystems",
    "rvlib/FileSystems/Amiga",
    "rvlib/FileSystems/CBM",
    "rvlib/Roms",
    "rvlib/ThirdParty",
    "rvlib/ThirdParty/xdms",
]

# (file, old text, new text): each old text must occur exactly once.
AUDIO_STATE_OLD = '        << volL.maximum\n        << volR.maximum;\n\n    } SERIALIZERS(serialize);\n'
AUDIO_STATE_NEW = "        << volL.maximum\n        << volR.maximum;\n\n        // Vitrine: the audio pipeline's running state (the sample position, the master volumes, the filters and the\n        // four samplers' pending samples), so that a restored snapshot sounds exactly as the original went on to.\n        worker\n\n        << fraction\n        << volL.current\n        << volR.current\n        << filter.loFilter.tmpL\n        << filter.loFilter.tmpR\n        << filter.ledFilter.tmpL\n        << filter.ledFilter.tmpR\n        << filter.hiFilter.tmpL\n        << filter.hiFilter.tmpR;\n\n        for (isize i = 0; i < 4; i++) serializeSampler(worker, sampler[i]);\n\n    } SERIALIZERS(serialize);\n\n    // Vitrine: a sampler's live samples (its key, the cycle, and the value), oldest first\n    template <class T>\n    void serializeSampler(T& worker, Sampler &s)\n    {\n        i64 count = s.count();\n        worker << count;\n\n        if constexpr (std::is_same_v<T, SerReader>) {\n\n            s.clear();\n            for (i64 j = 0; j < count; j++) {\n\n                i64 key = 0; i16 value = 0;\n                worker << key << value;\n                s.append(key, value);\n            }\n\n        } else {\n\n            for (isize j = 0, k = s.begin(); j < count; j++, k = s.next(k)) {\n\n                i64 key = s.keys[k]; i16 value = s.elements[k];\n                worker << key << value;\n            }\n        }\n    }\n"

RTC_PATCHES = [('Components/RTC/RTC.cpp', '#include "utl/io.h"\n', '#include "utl/io.h"\n#include <chrono> // Vitrine: UTC calendar conversions\n'), ('Components/RTC/RTC.h', '    // The result of the most recent query\n    i64 lastMeasuredValue = 0;\n', '    // The result of the most recent query\n    i64 lastMeasuredValue = 0;\n\npublic:\n\n    // Vitrine: the time the clock shows at power-on, in seconds since 1970 (UTC), from Vitrine\'s "rtc_start" setting.\n    // The clock counts emulated time from there, never the host\'s, so a run repeats.\n    i64 vitrineStart = 0;\n\nprivate:\n'), ('Components/RTC/RTC.cpp', "time_t\nRTC::getTime()\n{\n    Cycle result;\n    Cycle master = cpu.getMasterClock();\n    auto timeBetweenCalls = AS_SEC(master - lastCall);\n    \n    if (timeBetweenCalls > 2 || lastCall == 0) {\n        \n        /* If the time between two read accesses is long, or this function is being\n         * called for the first time, we compute the result based on the host machine's\n         * current time and the timeDiff offset.\n         */\n        lastMeasure = master;\n        lastMeasuredValue = (i64)time(nullptr);\n        result = (time_t)lastMeasuredValue + (time_t)timeDiff;\n\n    } else {\n\n        /* If the time between two read accesses is short, we compute the result\n         * based on the number of master-clock cycles that have elapsed since the\n         * host time was last queried.\n         *\n         * This ensures correct RTC behavior in warp mode.For example, during boot,\n         * Kickstart queries the RTC twice with a delay of over one second. If we\n         * always used the host machine's current time, the reported delay would be\n         * shorter than expected in warp mode.\n         */\n        auto elapsedTime = AS_SEC(master - lastMeasure);\n        result = (time_t)lastMeasuredValue + (time_t)elapsedTime;\n    }\n    \n    lastCall = master;\n    return result;\n}\n\n", "// Vitrine: calendar conversions in UTC, so the clock never depends on the host's time zone\nstatic std::tm\nvitrineUtc(time_t time)\n{\n    using namespace std::chrono;\n\n    auto secs = sys_seconds{seconds{(i64)time}};\n    auto day = floor<days>(secs);\n    year_month_day ymd{day};\n    hh_mm_ss hms{secs - day};\n\n    std::tm result = {};\n    result.tm_year = int(ymd.year()) - 1900;\n    result.tm_mon = int(unsigned(ymd.month())) - 1;\n    result.tm_mday = int(unsigned(ymd.day()));\n    result.tm_hour = int(hms.hours().count());\n    result.tm_min = int(hms.minutes().count());\n    result.tm_sec = int(hms.seconds().count());\n    result.tm_wday = int(weekday{day}.c_encoding());\n    result.tm_yday = int((day - sys_days{ymd.year() / January / 1}).count());\n    return result;\n}\n\n// Vitrine: the inverse, normalising out-of-range fields as mktime does\nstatic time_t\nvitrineFromUtc(const std::tm &t)\n{\n    using namespace std::chrono;\n\n    auto month = year{t.tm_year + 1900} / January + months{t.tm_mon};\n    auto day = sys_days{month / 1} + days{t.tm_mday - 1};\n    auto secs = sys_seconds{day} + hours{t.tm_hour} + minutes{t.tm_min} + seconds{t.tm_sec};\n    return (time_t)secs.time_since_epoch().count();\n}\n\ntime_t\nRTC::getTime()\n{\n    // Vitrine: emulated time since power-on, from the start Vitrine sets (vitrineStart), plus what the Amiga set\n    return (time_t)(vitrineStart + timeDiff + AS_SEC(cpu.getMasterClock()));\n}\n\n"), ('Components/RTC/RTC.cpp', '    timeDiff = (i64)(t - time(nullptr));\n', '    // Vitrine: the difference to the emulated clock (see getTime())\n    timeDiff = (i64)(t - (vitrineStart + AS_SEC(cpu.getMasterClock())));\n'), ('Components/RTC/RTC.cpp', '    auto t = utl::Time::local(rtcTime);\n', "    auto t = vitrineUtc(rtcTime); // Vitrine: UTC, not the host's time zone\n"), ('Components/RTC/RTC.cpp', '    time_t rtcTime = mktime(&t);\n', "    time_t rtcTime = vitrineFromUtc(t); // Vitrine: UTC, not the host's time zone\n")]

INPUT_PATCHES = [('utlib/include/utl/wrappers/Sticky.h', '        // Record the signal change\n        newValue = value;\n        change = when;\n    }\n};\n', "        // Record the signal change\n        newValue = value;\n        change = when;\n    }\n\n    // Vitrine: the signal's history, for a snapshot\n    template <class W>\n    void serialize(W& worker)\n    {\n        worker << oldValue << change << newValue;\n    }\n};\n"), ('Peripherals/Mouse/Mouse.h', '        } else {\n\n            worker\n\n            << config.pullUpResistors;\n        }\n', '        } else {\n\n            worker\n\n            << config.pullUpResistors\n\n            // Vitrine: where the mouse is and its buttons, so a restored snapshot takes the next input as the\n            // original did\n            << mouseX\n            << mouseY\n            << oldMouseX\n            << oldMouseY\n            << targetX\n            << targetY;\n\n            leftButton.serialize(worker);\n            middleButton.serialize(worker);\n            rightButton.serialize(worker);\n        }\n'), ('Peripherals/Joystick/Joystick.h', '            << config.autofire\n            << config.autofireBursts\n            << config.autofireBullets\n            << config.autofireDelay;\n        }\n', '            << config.autofire\n            << config.autofireBursts\n            << config.autofireBullets\n            << config.autofireDelay\n\n            // Vitrine: the stick and buttons as held, so a restored snapshot takes the next input as the original did\n            << button\n            << button2\n            << button3\n            << axisX\n            << axisY\n            << bulletCounter\n            << nextAutofireFrame\n            << nextAutofireReleaseFrame;\n        }\n'), ('Peripherals/Keyboard/Keyboard.h', '        worker\n\n        << config.accurate;\n\n    } SERIALIZERS(serialize);\n', '        worker\n\n        << config.accurate\n\n        // Vitrine: the keys held, so a restored snapshot takes the next key events as the original did\n        << keyDown;\n\n    } SERIALIZERS(serialize);\n'), ('Peripherals/Joystick/Joystick.cpp', 'Joystick::_didLoad()\n{\n    // Discard any active joystick movements\n    button = false;\n    axisX = 0;\n    axisY = 0;\n}\n', 'Joystick::_didLoad()\n{\n    // Vitrine: the stick and buttons come from the snapshot (see serialize()), as the machine had them\n}\n')]

# Vitrine: a file system Vitrine builds (a WHDLoad pack's disk) must come out the same every time.
FS_TIME_PATCHES = [('rvlib/FileSystems/Amiga/FSBlock.cpp', '            setCreationDate(time(nullptr));      // Creation date\n            setModificationDate(time(nullptr));  // Modification date\n', "            setCreationDate(time_t(631152000));  // Creation date (Vitrine: a fixed 1990-01-01, never the host's clock)\n            setModificationDate(time_t(631152000)); // Modification date (Vitrine: as above)\n"), ('rvlib/FileSystems/Amiga/FSBlock.cpp', '            setCreationDate(time(nullptr));      // Creation date\n            set32(-1, 2);                        // Sub type\n', "            setCreationDate(time_t(631152000));  // Creation date (Vitrine: a fixed 1990-01-01, never the host's clock)\n            set32(-1, 2);                        // Sub type\n"), ('rvlib/FileSystems/Amiga/FSBlock.cpp', '            setCreationDate(time(nullptr));      // Creation date\n            set32(-1, (u32)-3);                  // Sub type\n', "            setCreationDate(time_t(631152000));  // Creation date (Vitrine: a fixed 1990-01-01, never the host's clock)\n            set32(-1, (u32)-3);                  // Sub type\n")]

# Vitrine: the floppy drive's head steps, counted for the drive sounds.
STEP_PATCHES = [('Peripherals/Drive/FloppyDrive.h', '    u64 cylinderHistory;\n', "    u64 cylinderHistory;\n\npublic:\n\n    // Vitrine: every head step ever taken, for the GUI's drive sounds (not in a snapshot: only its changes are heard)\n    u64 vitrineSteps = 0;\n\nprivate:\n"), ('Peripherals/Drive/FloppyDrive.cpp', '    if (didStep) {\n\n        // Push drive head forward\n', '    if (didStep) {\n\n        vitrineSteps++; // Vitrine: see FloppyDrive.h\n\n        // Push drive head forward\n')]

# Vitrine: the CD32's Akiko on the CIA mirror's 0xB8 page, and a hook at the end of each line for its drive.
AKIKO_PATCHES = [('Components/Memory/Memory.h', '    // The last value on the data bus\n    u16 dataBus;\n', "    // The last value on the data bus\n    u16 dataBus;\n\npublic:\n\n    /* Vitrine: a device Vitrine adds on the CIAs' mirror pages, in 0xB80000-0xB8FFFF (the CD32's Akiko), reached\n     * through plain function pointers (no virtual calls on the bus); nullptr: the CIA mirror as before.\n     */\n    struct VitrineBusDevice {\n        void *context;\n        u8 (*read8)(void *context, u32 addr);\n        u16 (*read16)(void *context, u32 addr);\n        void (*write8)(void *context, u32 addr, u8 value);\n        void (*write16)(void *context, u32 addr, u16 value);\n    };\n    VitrineBusDevice *vitrineAkiko = nullptr;\n\nprivate:\n"), ('Components/Memory/Memory.cpp', '        case MemSrc::CIA_MIRROR:    return peek8 <Accessor::CPU, MemSrc::CIA>      (addr);\n', '        case MemSrc::CIA_MIRROR:    if (vitrineAkiko && (addr >> 16 & 0xFF) == 0xB8) { dataBus = vitrineAkiko->read8(vitrineAkiko->context, addr); return u8(dataBus); } // Vitrine\n                                    return peek8 <Accessor::CPU, MemSrc::CIA>      (addr);\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::CIA_MIRROR:    return peek16 <Accessor::CPU, MemSrc::CIA>      (addr);\n', '        case MemSrc::CIA_MIRROR:    if (vitrineAkiko && (addr >> 16 & 0xFF) == 0xB8) { dataBus = vitrineAkiko->read16(vitrineAkiko->context, addr); return dataBus; } // Vitrine\n                                    return peek16 <Accessor::CPU, MemSrc::CIA>      (addr);\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::CIA_MIRROR:    return spypeek16 <Accessor::CPU, MemSrc::CIA>      (addr);\n', '        case MemSrc::CIA_MIRROR:    if (vitrineAkiko && (addr >> 16 & 0xFF) == 0xB8) return 0; // Vitrine: not read by the debugger\n                                    return spypeek16 <Accessor::CPU, MemSrc::CIA>      (addr);\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::CIA_MIRROR:    poke8 <Accessor::CPU, MemSrc::CIA>      (addr, value); return;\n', '        case MemSrc::CIA_MIRROR:    if (vitrineAkiko && (addr >> 16 & 0xFF) == 0xB8) { vitrineAkiko->write8(vitrineAkiko->context, addr, value); return; } // Vitrine\n                                    poke8 <Accessor::CPU, MemSrc::CIA>      (addr, value); return;\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::CIA_MIRROR:    poke16 <Accessor::CPU, MemSrc::CIA>      (addr, value); return;\n', '        case MemSrc::CIA_MIRROR:    if (vitrineAkiko && (addr >> 16 & 0xFF) == 0xB8) { vitrineAkiko->write16(vitrineAkiko->context, addr, value); return; } // Vitrine\n                                    poke16 <Accessor::CPU, MemSrc::CIA>      (addr, value); return;\n'), ('Components/Agnus/Agnus.h', '    Agnus(Amiga& ref);\n', "    Agnus(Amiga& ref);\n\n    // Vitrine: called at the end of every line (a device Vitrine adds, such as the CD32's drive, keeps its time)\n    void (*vitrineLineHook)(void *context) = nullptr;\n    void *vitrineLineContext = nullptr;\n"), ('Components/Agnus/Agnus.cpp', '    debugger.eolHandler();\n    xray.eolHandler();\n', '    debugger.eolHandler();\n    xray.eolHandler();\n\n    // Vitrine: see Agnus.h\n    if (vitrineLineHook) vitrineLineHook(vitrineLineContext);\n')]

# Vitrine: the CD32 pad on a joystick port.
CD32PAD_PATCHES = [('Peripherals/Joystick/Joystick.h', '            << nextAutofireFrame\n            << nextAutofireReleaseFrame;\n        }\n\n    } SERIALIZERS(serialize);\n', "            << nextAutofireFrame\n            << nextAutofireReleaseFrame\n\n            // Vitrine: a CD32 pad's shift register and its clock line as last seen\n            << vitrineCd32Buttons\n            << vitrineCd32Reg\n            << vitrineCd32Fire;\n        }\n\n    } SERIALIZERS(serialize);\n"), ('Peripherals/Joystick/Joystick.h', '    void changePra(u8 &pra) const;\n', "    void changePra(u8 &pra) const;\n\npublic:\n\n    /* Vitrine: a CD32 pad (the user's choice for the port). Pin 5 driven low through POTGO selects its pad mode;\n     * while it is high an 8-bit register loads the buttons (active low: blue, red, yellow, green, forward,\n     * reverse, play, then 1); in pad mode each rising edge of the fire line, now the CIA's output, shifts it left\n     * and pin 9 reads its top bit. After the MiSTer Minimig's rtl/userio.v (GPL-3.0-or-later).\n     */\n    bool vitrineCd32 = false;\n    u8 vitrineCd32Buttons = 0; // pressed: bit 0 blue, 1 red, 2 yellow, 3 green, 4 forward, 5 reverse, 6 play\n    mutable u8 vitrineCd32Reg = 0xFF;\n    bool vitrineCd32Fire = true;\n    bool vitrinePadMode(u16 potgo) const;\n    u8 vitrineCd32Load() const;\n    void vitrineCd32Potgo(u16 oldPotgo, u16 newPotgo);\n    void vitrineCd32Clock(u8 pa, u8 ddra);\n\n"), ('Peripherals/Joystick/Joystick.cpp', 'Joystick::changePotgo(u16 &potgo) const\n{\n    u16 maskR = port.isPort1() ? 0x0400 : 0x4000;\n    u16 maskM = port.isPort1() ? 0x0100 : 0x1000;\n\n', "Joystick::changePotgo(u16 &potgo) const\n{\n    u16 maskR = port.isPort1() ? 0x0400 : 0x4000;\n    u16 maskM = port.isPort1() ? 0x0100 : 0x1000;\n\n    // Vitrine: a CD32 pad in its pad mode answers on pin 9 with its register's top bit\n    if (vitrineCd32) {\n\n        if (vitrinePadMode(paula.potgo)) {\n\n            if (vitrineCd32Reg & 0x80) potgo |= maskR; else potgo &= ~maskR;\n            return;\n        }\n        vitrineCd32Reg = vitrineCd32Load();\n    }\n\n"), ('Peripherals/Joystick/Joystick.cpp', '    u16 mask = port.isPort1() ? 0x40 : 0x80;\n\n    if (button) pra &= ~mask;\n}\n', "    u16 mask = port.isPort1() ? 0x40 : 0x80;\n\n    // Vitrine: in a CD32 pad's pad mode the fire line is the computer's clock output\n    if (vitrineCd32 && vitrinePadMode(paula.potgo)) return;\n\n    if (button) pra &= ~mask;\n}\n\n// Vitrine: the CD32 pad (see Joystick.h)\nbool\nJoystick::vitrinePadMode(u16 potgo) const\n{\n    u16 out = port.isPort1() ? 0x0200 : 0x2000;\n    u16 dat = port.isPort1() ? 0x0100 : 0x1000;\n    return (potgo & out) && !(potgo & dat);\n}\n\nu8\nJoystick::vitrineCd32Load() const\n{\n    u8 b = vitrineCd32Buttons;\n    u8 pressed = u8(((b >> 0) & 1) << 7 | ((b >> 1) & 1) << 6 | ((b >> 2) & 1) << 5 | ((b >> 3) & 1) << 4 |\n                    ((b >> 4) & 1) << 3 | ((b >> 5) & 1) << 2 | ((b >> 6) & 1) << 1);\n    return u8(~pressed | 0x01);\n}\n\nvoid\nJoystick::vitrineCd32Potgo(u16 oldPotgo, u16 newPotgo)\n{\n    // entering the pad mode keeps the buttons as they were while pin 5 was high\n    if (vitrineCd32 && !vitrinePadMode(oldPotgo) && vitrinePadMode(newPotgo)) vitrineCd32Reg = vitrineCd32Load();\n}\n\nvoid\nJoystick::vitrineCd32Clock(u8 pa, u8 ddra)\n{\n    if (!vitrineCd32) return;\n    u8 mask = port.isPort1() ? 0x40 : 0x80;\n    bool line = (ddra & mask) ? (pa & mask) != 0 : true;\n    if (!vitrinePadMode(paula.potgo)) {\n        vitrineCd32Reg = vitrineCd32Load();\n    } else if (line && !vitrineCd32Fire) {\n        vitrineCd32Reg = u8(vitrineCd32Reg << 1);\n    }\n    vitrineCd32Fire = line;\n}\n"), ('Components/Paula/PaulaRegs.cpp', '    potgo = value;\n', '    // Vitrine: a CD32 pad takes its buttons as pin 5 goes low (see Joystick.h)\n    controlPort1.joystick.vitrineCd32Potgo(potgo, value);\n    controlPort2.joystick.vitrineCd32Potgo(potgo, value);\n\n    potgo = value;\n'), ('Components/CIA/CIA.cpp', '    u8 oldpa = pa;\n    pa = computePA();\n', '    u8 oldpa = pa;\n    pa = computePA();\n\n    // Vitrine: the fire lines clock a CD32 pad (see Joystick.h)\n    controlPort1.joystick.vitrineCd32Clock(pa, ddra);\n    controlPort2.joystick.vitrineCd32Clock(pa, ddra);\n')]

# Vitrine: a device on the parallel port (the four-player adapter).
PARALLEL_PATCHES = [('Components/CIA/CIA.h', '    // Emulates the reception of a keycode from the keyboard\n    void setKeyCode(u8 keyCode);\n};\n', "    // Emulates the reception of a keycode from the keyboard\n    void setKeyCode(u8 keyCode);\n\n    // Vitrine: the parallel port's data lines as a device drives them (port B's inputs; 0xFF: nothing)\n    u8 vitrineParallelData = 0xFF;\n};\n"), ('Components/CIA/CIA.h', '    CIAB(Amiga& ref) : CIA(ref, 1) { };\n', "    CIAB(Amiga& ref) : CIA(ref, 1) { };\n\n    // Vitrine: the parallel port's BUSY (bit 0), POUT (bit 1) and SEL (bit 2) lines as a device drives them\n    u8 vitrineParallelStatus = 0xFF;\n"), ('Components/CIA/CIA.cpp', 'CIAA::portBexternal() const\n{\n    return 0xFF;\n}\n', 'CIAA::portBexternal() const\n{\n    return vitrineParallelData; // Vitrine: see CIA.h\n}\n'), ('Components/CIA/CIA.cpp', '    // Parallel port\n    // NOT IMPLEMENTED\n', '    // Parallel port (Vitrine: the lines a device drives, see CIA.h)\n    result &= u8(vitrineParallelStatus | 0xF8);\n')]

# Vitrine: the CDTV's DMAC as a Zorro II board first in the chain, and its battery-backed RAM at 0xDC8000.
CDTV_PATCHES = [('Components/Zorro/ZorroBoard.h', '    // Updates the current memory map\n    virtual void updateMemSrcTables() { };\n};\n\n}\n', '    // Updates the current memory map\n    virtual void updateMemSrcTables() { };\n};\n\n/* Vitrine: a Zorro II board Vitrine adds (the CDTV\'s DMAC), first in the autoconfig chain, its 64 KB reached through\n * plain function pointers; no device: not plugged in.\n */\nclass VitrineBoard final : public ZorroBoard {\n\npublic:\n\n    struct Device {\n        void *context;\n        u8 (*read8)(void *context, u32 addr);\n        u16 (*read16)(void *context, u32 addr);\n        void (*write8)(void *context, u32 addr, u8 value);\n        void (*write16)(void *context, u32 addr, u16 value);\n        u8 product;\n        u8 flags;\n        u16 manufacturer;\n    };\n    Device *device = nullptr;\n\n    using ZorroBoard::ZorroBoard;\n    VitrineBoard& operator= (const VitrineBoard& other) {\n\n        CLONE(baseAddr)\n        CLONE(state)\n        return *this;\n    }\n\nprivate:\n\n    template <class T>\n    void serialize(T& worker)\n    {\n        if (isSoftResetter(worker)) return;\n        worker << baseAddr << state;\n\n    } SERIALIZERS(serialize);\n\n    void _didReset(bool hard) override;\n\npublic:\n\n    const Options &getOptions() const override { return options; }\n    bool pluggedIn() const override { return device != nullptr; }\n    isize pages() const override { return 1; }\n    u8 type() const override { return ERT_ZORROII; }\n    u8 product() const override { return device ? device->product : 0; }\n    u8 flags() const override { return device ? device->flags : 0; }\n    u16 manufacturer() const override { return device ? device->manufacturer : 0; }\n    u32 serialNumber() const override { return 0; }\n    u16 initDiagVec() const override { return 0; }\n    string vendorName() const override { return "Commodore"; }\n    string productName() const override { return "DMAC"; }\n    string revisionName() const override { return "1"; }\n\nprivate:\n\n    void updateMemSrcTables() override;\n    u8 peek8(u32 addr) override { return device->read8(device->context, addr); }\n    u16 peek16(u32 addr) override { return device->read16(device->context, addr); }\n    u8 spypeek8(u32 addr) const override { return 0; }\n    u16 spypeek16(u32 addr) const override { return 0; }\n    void poke8(u32 addr, u8 value) override { device->write8(device->context, addr, value); }\n    void poke16(u32 addr, u16 value) override { device->write16(device->context, addr, value); }\n};\n\n}\n'), ('Components/Zorro/ZorroBoard.cpp', 'ZorroBoard::shutup()\n{\n    state = BoardState::SHUTUP;\n}\n\n}\n', 'ZorroBoard::shutup()\n{\n    state = BoardState::SHUTUP;\n}\n\n// Vitrine: see ZorroBoard.h\nvoid\nVitrineBoard::_didReset(bool hard)\n{\n    state = pluggedIn() ? BoardState::AUTOCONF : BoardState::SHUTUP; // on a soft reset too (see HdController)\n    (void)hard;\n}\n\nvoid\nVitrineBoard::updateMemSrcTables()\n{\n    if (baseAddr == 0) return;\n    mem.cpuMemSrc[firstPage()] = MemSrc::ZOR2;\n}\n\n}\n'), ('Components/Zorro/ZorroManager.h', '    static constexpr isize slotCount = 7;', '    static constexpr isize slotCount = 8; // Vitrine: one more, its own board first'), ('Components/Zorro/ZorroManager.h', '    ZorroBoard *slots[slotCount + 1] = {\n        \n        &ramExpansion,', '    ZorroBoard *slots[slotCount + 1] = {\n        \n        &vitrineBoard, // Vitrine\n        &ramExpansion,'), ('Components/Amiga.h', '    DiagBoard diagBoard= DiagBoard(*this);\n', '    DiagBoard diagBoard= DiagBoard(*this);\n    VitrineBoard vitrineBoard = VitrineBoard(*this); // Vitrine\n'), ('Components/Amiga.h', '        CLONE(diagBoard)\n', '        CLONE(diagBoard)\n        CLONE(vitrineBoard)\n'), ('Components/Amiga.cpp', '        &diagBoard,\n', '        &diagBoard,\n        &vitrineBoard, // Vitrine\n'), ('Infrastructure/SubComponent.h', '    class DiagBoard &diagBoard;\n', '    class DiagBoard &diagBoard;\n    class VitrineBoard &vitrineBoard; // Vitrine\n'), ('Infrastructure/SubComponent.cpp', 'diagBoard(ref.diagBoard),\n', 'diagBoard(ref.diagBoard),\nvitrineBoard(ref.vitrineBoard),\n'), ('Components/Memory/Memory.h', '    VitrineBusDevice *vitrineAkiko = nullptr;\n', "    VitrineBusDevice *vitrineAkiko = nullptr;\n    VitrineBusDevice *vitrineDc8 = nullptr; // 0xDC8000-0xDCFFFF (the CDTV's battery-backed RAM)\n"), ('Components/Memory/Memory.cpp', '        case MemSrc::RTC:           return peek8 <Accessor::CPU, MemSrc::RTC>      (addr);\n', '        case MemSrc::RTC:           if (vitrineDc8 && (addr & 0xFF8000) == 0xDC8000) { dataBus = vitrineDc8->read8(vitrineDc8->context, addr); return u8(dataBus); } // Vitrine\n                                    return peek8 <Accessor::CPU, MemSrc::RTC>      (addr);\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::RTC:           return peek16 <Accessor::CPU, MemSrc::RTC>      (addr);\n', '        case MemSrc::RTC:           if (vitrineDc8 && (addr & 0xFF8000) == 0xDC8000) { dataBus = vitrineDc8->read16(vitrineDc8->context, addr); return dataBus; } // Vitrine\n                                    return peek16 <Accessor::CPU, MemSrc::RTC>      (addr);\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::RTC:           return spypeek16 <Accessor::CPU, MemSrc::RTC>      (addr);\n', '        case MemSrc::RTC:           if (vitrineDc8 && (addr & 0xFF8000) == 0xDC8000) return vitrineDc8->read16(vitrineDc8->context, addr); // Vitrine: plain memory\n                                    return spypeek16 <Accessor::CPU, MemSrc::RTC>      (addr);\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::RTC:           poke8 <Accessor::CPU, MemSrc::RTC>      (addr, value); return;\n', '        case MemSrc::RTC:           if (vitrineDc8 && (addr & 0xFF8000) == 0xDC8000) { vitrineDc8->write8(vitrineDc8->context, addr, value); return; } // Vitrine\n                                    poke8 <Accessor::CPU, MemSrc::RTC>      (addr, value); return;\n'), ('Components/Memory/Memory.cpp', '        case MemSrc::RTC:           poke16 <Accessor::CPU, MemSrc::RTC>      (addr, value); return;\n', '        case MemSrc::RTC:           if (vitrineDc8 && (addr & 0xFF8000) == 0xDC8000) { vitrineDc8->write16(vitrineDc8->context, addr, value); return; } // Vitrine\n                                    poke16 <Accessor::CPU, MemSrc::RTC>      (addr, value); return;\n')]

# Vitrine: a loaded snapshot keeps the samplers it restored.
SAMPLER_LOAD_PATCHES = [('Ports/ControlPort.h', '        << mouseCounterX\n        << mouseCounterY\n        << chargeDX\n        << chargeDY;\n', '        << mouseCounterX\n        << mouseCounterY\n        << chargeDX\n        << chargeDY\n\n        // Vitrine: the mouse position the counters last moved to, which the next movement is measured from\n        << mouseX\n        << mouseY;\n'), ('Components/Paula/Paula.cpp', 'Paula::_didLoad()\n{\n    audioPort.clear();\n}\n', 'Paula::_didLoad()\n{\n    // Vitrine: the filters come back with the snapshot; Vitrine empties the output stream itself after a load\n}\n'), ('Ports/AudioPort.cpp', 'AudioPort::_didLoad()\n{\n    for (isize i = 0; i < 4; i++) sampler[i].reset();\n}\n', 'AudioPort::_didLoad()\n{\n    // Vitrine: the samplers come back with the snapshot (serializeSampler), so a loaded state sounds as it was saved\n}\n')]

# Vitrine: the CD32's CIA-A PA0 mutes the CD audio; the ROM overlay holds only from reset.
CD32_OVERLAY_PATCHES = [('Components/Memory/Memory.h', "    VitrineBusDevice *vitrineDc8 = nullptr; // 0xDC8000-0xDCFFFF (the CDTV's battery-backed RAM)\n", "    VitrineBusDevice *vitrineDc8 = nullptr; // 0xDC8000-0xDCFFFF (the CDTV's battery-backed RAM)\n\n    /* Vitrine: false on the CD32, whose CIA-A PA0 is the CD audio's mute, not the ROM overlay: the overlay holds\n     * only from reset until Kickstart makes PA0 an output. vitrineOvl is the overlay the tables were built with.\n     */\n    bool vitrineCiaOverlay = true;\n    bool vitrineOvl = false;\n"), ('Components/Memory/Memory.cpp', '    bool ovl = ciaa.getPA() & 1;\n', '    bool ovl = ciaa.getPA() & 1;\n    if (!vitrineCiaOverlay) ovl = ovl && !(ciaa.vitrineDdra() & 1); // Vitrine: see Memory.h\n    vitrineOvl = ovl;\n'), ('Components/CIA/CIA.h', '    // Emulates the reception of a keycode from the keyboard\n    void setKeyCode(u8 keyCode);\n', "    // Emulates the reception of a keycode from the keyboard\n    void setKeyCode(u8 keyCode);\n\n    // Vitrine: port A's data direction (the CD32's overlay and mute)\n    u8 vitrineDdra() const { return ddra; }\n"), ('Components/CIA/CIA.cpp', '    // Check the OVL bit which controls the Kickstart ROM overlay\n    if ((oldpa ^ pa) & 0b00000001) {\n', '    // Check the OVL bit which controls the Kickstart ROM overlay\n    // Vitrine: or, on the CD32, whether PA0 has become an output (see Memory.h)\n    if (((oldpa ^ pa) & 0b00000001) ||\n        (!mem.vitrineCiaOverlay && mem.vitrineOvl != ((pa & 1) && !(ddra & 1)))) {\n')]

# Vitrine: ECS's programmable beam (BEAMCON0's VARBEAMEN with HTOTAL and VTOTAL): productivity and other modes.
VARBEAM_PATCHES = [('Components/Agnus/Agnus.h', '    template<EventSlot s> void schedulePos(isize vpos, isize hpos, EventID id) {\n\n        assert(vpos > pos.v || (vpos == pos.v && hpos >= pos.h));\n', '    template<EventSlot s> void schedulePos(isize vpos, isize hpos, EventID id) {\n\n        assert(pos.varH || vpos > pos.v || (vpos == pos.v && hpos >= pos.h)); // Vitrine: a programmed frame may be shorter\n'), ('Components/Agnus/Agnus.h', '    template<EventSlot s> void schedulePos(isize vpos, isize hpos, EventID id, i64 data) {\n\n        assert(vpos > pos.v || (vpos == pos.v && hpos >= pos.h));\n', '    template<EventSlot s> void schedulePos(isize vpos, isize hpos, EventID id, i64 data) {\n\n        assert(pos.varH || vpos > pos.v || (vpos == pos.v && hpos >= pos.h)); // Vitrine: a programmed frame may be shorter\n'), ('Components/Agnus/Agnus.h', '    template<EventSlot s> void reschedulePos(i16 vpos, i16 hpos) {\n\n        assert(vpos > pos.v || (vpos == pos.v && hpos >= pos.h));\n', '    template<EventSlot s> void reschedulePos(i16 vpos, i16 hpos) {\n\n        assert(pos.varH || vpos > pos.v || (vpos == pos.v && hpos >= pos.h)); // Vitrine: a programmed frame may be shorter\n'), ('Components/Agnus/AgnusEvents.cpp', '    schedulePos<SLOT_VBL>(5, 178, VBL_STROBE2);\n', '    // Vitrine: on a programmed line shorter than that, its last cycle\n    schedulePos<SLOT_VBL>(5, pos.varH ? std::min(isize(178), pos.hMax()) : 178, VBL_STROBE2);\n'), ('Components/Agnus/AgnusEvents.cpp', '            assert(!isPAL() || pos.v == 5);\n            assert(!isPAL() || pos.h == 178);\n', '            assert(!isPAL() || pos.v == 5);\n            assert(!isPAL() || pos.varH || pos.h == 178); // Vitrine: varH\n'), ('Infrastructure/Constants.h', 'static const isize VPOS_CNT =           PAL::VPOS_CNT;\nstatic const isize VPOS_MAX =           PAL::VPOS_MAX;\n', "// Vitrine: room for a programmed frame (BEAMCON0's VARBEAMEN with VTOTAL), as ECS's 525-line productivity mode\nstatic const isize VPOS_CNT =           628;\nstatic const isize VPOS_MAX =           627;\n"), ('Infrastructure/Constants.h', 'static const isize VPIXELS =    313;                // VPOS_CNT\n', 'static const isize VPIXELS =    628;                // VPOS_CNT (Vitrine: was 313)\n'), ('Media/Snapshot.h', '    u32 screen[(HPIXELS / 2) * (VPIXELS / 1)];\n', "    u32 screen[(HPIXELS / 2) * PAL::VPOS_CNT]; // Vitrine: a PAL frame's, as before VPIXELS grew\n"), ('Components/Agnus/Beam.h', '    TV type;\n', "    TV type;\n\n    // Vitrine: a programmed line and frame (BEAMCON0's VARBEAMEN): HTOTAL + 1 and VTOTAL + 1; 0 when off\n    isize varH = 0;\n    isize varV = 0;\n"), ('Components/Agnus/Beam.h', '        << lolToggle\n        << type;\n', '        << lolToggle\n        << type\n        << varH\n        << varV;\n'), ('Components/Agnus/Beam.h', '    isize hCnt() const { return lol ? 228 : 227; }\n    isize hMax() const { return lol ? 227 : 226; }\n', '    isize hCnt() const { return varH ? varH : lol ? 228 : 227; } // Vitrine: varH\n    isize hMax() const { return varH ? varH - 1 : lol ? 227 : 226; }\n'), ('Components/Agnus/Beam.h', '    isize vCnt() const { return type == TV::PAL ? vCntPal() : vCntNtsc(); }\n    isize vMax() const { return type == TV::PAL ? vMaxPal() : vMaxNtsc(); }\n', '    isize vCnt() const { return varV ? varV : type == TV::PAL ? vCntPal() : vCntNtsc(); } // Vitrine: varV\n    isize vMax() const { return varV ? varV - 1 : type == TV::PAL ? vMaxPal() : vMaxNtsc(); }\n'), ('Components/Agnus/Beam.cpp', '        cycles = i < PAL::HPOS_MAX ? i : PAL::HPOS_MAX;\n        i -= cycles;\n        h += cycles;\n', '        cycles = i < hMax() ? i : hMax(); // Vitrine: a programmed line can be shorter\n        i -= cycles;\n        h += cycles;\n'), ('Components/Agnus/Beam.cpp', '        cycles = i < PAL::HPOS_MAX ? i : PAL::HPOS_MAX;\n        i -= cycles;\n        h -= cycles;\n', '        cycles = i < hMax() ? i : hMax(); // Vitrine: a programmed line can be shorter\n        i -= cycles;\n        h -= cycles;\n'), ('Components/Agnus/Beam.cpp', '    if (b.v == v2 && h2 < b.h) {\n\n        b = b + PAL::HPOS_CNT;\n        result += PAL::HPOS_CNT;\n    }\n', "    if (b.v == v2 && h2 < b.h) {\n\n        auto n = b.hCnt(); // Vitrine: the line's own length\n        b = b + n;\n        result += n;\n    }\n"), ('Components/Agnus/Beam.cpp', '    while (b.v != v2) {\n\n        b = b + PAL::HPOS_CNT;\n        result += PAL::HPOS_CNT;\n', "    while (b.v != v2) {\n\n        auto n = b.hCnt(); // Vitrine: the line's own length\n        b = b + n;\n        result += n;\n"), ('Components/Agnus/Beam.cpp', 'isize\nBeam::cyclesPerFrame() const\n{\n', 'isize\nBeam::cyclesPerFrame() const\n{\n    if (varH) return varH * varV; // Vitrine: a programmed frame\n'), ('Components/Agnus/Beam.cpp', 'isize\nBeam::cyclesPerFrames(isize count) const\n{\n', 'isize\nBeam::cyclesPerFrames(isize count) const\n{\n    if (varH) return count * varH * varV; // Vitrine: a programmed frame\n'), ('Components/Agnus/Agnus.h', '    void pokeBEAMCON0(u16 value);\n', "    void pokeBEAMCON0(u16 value);\n\n    // Vitrine: BEAMCON0 as last written, and the programmed beam (VARBEAMEN, HTOTAL, VTOTAL) taken at a line's end\n    u16 vitrineBeamcon0 = 0;\n    void vitrineLatchVarBeam();\n"), ('Components/Agnus/Agnus.h', '        << hhposw\n', '        << hhposw\n        << vitrineBeamcon0\n'), ('Components/Agnus/AgnusRegs.cpp', '    if (agnus.isOCS()) return;\n\n    // 15: unused       11: LOLDIS      7: VARBEAMEN    3: unused\n', '    if (agnus.isOCS()) return;\n\n    vitrineBeamcon0 = value; // Vitrine: see Agnus.h\n\n    // 15: unused       11: LOLDIS      7: VARBEAMEN    3: unused\n'), ('Components/Agnus/Agnus.cpp', '    assert(pos.h == PAL::HPOS_CNT || pos.h == NTSC::HPOS_CNT);\n\n    // Pass control to the debuggers\n', '    assert(pos.h == pos.hCnt() || pos.h == PAL::HPOS_CNT || pos.h == NTSC::HPOS_CNT); // Vitrine: hCnt()\n\n    // Pass control to the debuggers\n'), ('Components/Agnus/Agnus.cpp', '    // Move to the next line\n    pos.eol();\n', '    // Vitrine: a programmed line and frame take effect from the next line\n    vitrineLatchVarBeam();\n\n    // Move to the next line\n    pos.eol();\n'), ('Components/Agnus/Agnus.cpp', 'void\nAgnus::eofHandler()\n', "// Vitrine: see Agnus.h. HTOTAL counts the line's DMA cycles less one (8 bits), VTOTAL the frame's lines less one.\nvoid\nAgnus::vitrineLatchVarBeam()\n{\n    isize h = 0, v = 0;\n    if (!isOCS() && (vitrineBeamcon0 & 0x80)) {\n        h = std::clamp(isize(htotal & 0xFF) + 1, isize(0x40), isize(HPOS_CNT));\n        v = std::clamp(isize(vtotal & 0x7FF) + 1, isize(64), isize(VPOS_CNT));\n    }\n    if (h == pos.varH && v == pos.varV) return;\n    pos.varH = h;\n    pos.varV = v;\n    sequencer.vitrineSetLineEnd(h ? h - 1 : 0);\n}\n\nvoid\nAgnus::eofHandler()\n"), ('Components/Agnus/AgnusEvents.cpp', '            assert(pos.h == PAL::HPOS_MAX || pos.h == NTSC::HPOS_MAX);\n\n            if (pos.h == PAL::HPOS_MAX && pos.lol) {\n', '            assert(pos.h == pos.hMax() || pos.h == PAL::HPOS_MAX || pos.h == NTSC::HPOS_MAX); // Vitrine: hMax()\n\n            if (!pos.varH && pos.h == PAL::HPOS_MAX && pos.lol) {\n'), ('Components/Agnus/Sequencer/Sequencer.h', '    void updateDasJumpTable(i16 end = HPOS_MAX);\n', '    void updateDasJumpTable(i16 end = HPOS_MAX);\n\npublic:\n\n    // Vitrine: a programmed line ends at `hmax` (0: the standard line): the sprite DMA update and the end of the\n    // line move there, and the slots after it are empty\n    void vitrineSetLineEnd(isize hmax);\n\nprivate:\n'), ('Components/Agnus/Sequencer/SequencerDas.cpp', 'void\nSequencer::initDasEvents()\n', '// Vitrine: see Sequencer.h. The slots from 0x38 on are the same in every DMACON table.\nvoid\nSequencer::vitrineSetLineEnd(isize hmax)\n{\n    for (isize i = 0x38; i < HPOS_CNT; i++) dasEvent[i] = dasDMA[0][i];\n    if (hmax > 0) {\n        for (isize i = hmax + 1; i < HPOS_CNT; i++) dasEvent[i] = EVENT_NONE;\n        for (isize i = 0x38; i <= hmax; i++) if (dasEvent[i] == DAS_SDMA || dasEvent[i] == DAS_EOL) dasEvent[i] = EVENT_NONE;\n        if (0x66 > hmax - 2) dasEvent[hmax - 2] = DAS_TICK;\n        dasEvent[hmax - 1] = DAS_SDMA;\n        dasEvent[hmax] = DAS_EOL;\n        dasEvent[HPOS_MAX] = DAS_EOL; // never reached: the line ends first; a next event for the scheduler\n    }\n    for (isize i = 0; i < HPOS_CNT; i++) nextDasEvent[i] = HPOS_MAX;\n    updateDasJumpTable();\n}\n\nvoid\nSequencer::initDasEvents()\n'), ('Components/Agnus/Sequencer/Sequencer.cpp', '    if (agnus.pos.v == vstop || agnus.pos.v == (agnus.isPAL() ? 312 : 262)) {\n', '    if (agnus.pos.v == vstop ||\n        agnus.pos.v == (agnus.pos.varV ? agnus.pos.varV - 1 : agnus.isPAL() ? 312 : 262)) { // Vitrine: varV\n')]

# Vitrine: snapshots without the per-component checksum, which cost rewind more than the rest of a capture.
SNAPSHOT_SPEED_PATCHES = [('Infrastructure/CoreComponent.cpp', '        write64(ptr, c->size(false));\n        write64(ptr, c->checksum(false));\n', "        write64(ptr, c->size(false));\n        write64(ptr, 0); // Vitrine: no checksum (hashing megabytes a byte at a time made rewind's captures too slow)\n"), ('Infrastructure/CoreComponent.cpp', '        if (size != count || hash != c->checksum(false) || SNAP_CORRUPTED) {\n', '        // Vitrine: a zero hash is a snapshot saved without one (see save()); older ones are still checked\n        if (size != count || (hash != 0 && hash != c->checksum(false)) || SNAP_CORRUPTED) {\n')]

# Vitrine: hard disk images of several gigabytes read from their files as used, with the pages written listed for
# Vitrine's own state (vAmiga's snapshot holds only the file's path).
HDF_STREAM_PATCHES = [('rvlib/Devices/DeviceTypes.h', 'static const isize HDR_H_MAX =  16;     ///< Maximum number of heads\n', 'static const isize HDR_H_MAX =  255;    ///< Maximum number of heads (Vitrine: 255, as RDBs made by HDToolBox and WinUAE give large drives; the controller addresses blocks, never CHS)\n'), ('utlib/src/io/Files.cpp', 'getSizeOfFile(const fs::path &path)\n{\n    struct stat fileProperties;\n\n    if (stat(path.string().c_str(), &fileProperties) != 0)\n        return -1;\n\n    return (isize)fileProperties.st_size;\n}\n', "getSizeOfFile(const fs::path &path)\n{\n    // Vitrine: std::filesystem, whose sizes are 64-bit everywhere (Windows' stat() fails on files of 2 GB and more)\n    std::error_code ec;\n    auto size = fs::file_size(path, ec);\n\n    if (ec)\n        return -1;\n\n    return (isize)size;\n}\n"), ('utlib/src/storage/BackedBuffer.cpp', '#include <new>\n#include <utility>\n\nnamespace utl {\n', "#include <new>\n#include <utility>\n\n#ifdef _WIN32\n#ifndef WIN32_LEAN_AND_MEAN\n#define WIN32_LEAN_AND_MEAN\n#endif\n#ifndef NOMINMAX\n#define NOMINMAX\n#endif\n#include <windows.h>\n#endif\n\nnamespace utl {\n\n#ifdef _WIN32\n/* Vitrine: Windows' malloc commits the whole size against the system's commit limit up front, so an image of\n * several gigabytes took all the memory there was before a block of it was read. Address space is reserved\n * instead, and each page committed as fetch() fills it (zeroed by the system, then overwritten).\n */\nstatic u8 *\nvitrineReserve(isize size)\n{\n    return (u8 *)VirtualAlloc(nullptr, size_t(size), MEM_RESERVE, PAGE_READWRITE);\n}\n\nstatic void\nvitrineCommit(u8 *ptr, isize len)\n{\n    if (len > 0 && !VirtualAlloc(ptr, size_t(len), MEM_COMMIT, PAGE_READWRITE)) throw std::bad_alloc();\n}\n\nstatic void\nvitrineRelease(u8 *ptr)\n{\n    if (ptr) VirtualFree(ptr, 0, MEM_RELEASE);\n}\n#endif\n"), ('utlib/src/storage/BackedBuffer.cpp', '        mem = (u8 *)std::malloc(size_t(size));\n        if (!mem) throw std::bad_alloc();\n', '#ifdef _WIN32\n        mem = vitrineReserve(size); // Vitrine: see vitrineReserve()\n#else\n        mem = (u8 *)std::malloc(size_t(size));\n#endif\n        if (!mem) throw std::bad_alloc();\n'), ('utlib/src/storage/BackedBuffer.cpp', '    if (size) {\n\n        newMem = (u8 *)std::realloc(mem, size_t(size));\n        if (!newMem) throw std::bad_alloc();\n\n    } else {\n\n        std::free(mem);\n    }\n', '#ifdef _WIN32\n    // Vitrine: a fresh reservation, with the pages loaded so far carried over (see vitrineReserve())\n    if (size) {\n\n        newMem = vitrineReserve(size);\n        if (!newMem) throw std::bad_alloc();\n\n        auto keep = std::min(size, oldBytes);\n        for (isize p = 0; p * pageSize < keep; p++) {\n\n            if (pages[p] == Page::Absent) continue;\n            auto len = std::min(pageSize, keep - p * pageSize);\n            vitrineCommit(newMem + p * pageSize, len);\n            std::memcpy(newMem + p * pageSize, mem + p * pageSize, size_t(len));\n        }\n    }\n    vitrineRelease(mem);\n#else\n    if (size) {\n\n        newMem = (u8 *)std::realloc(mem, size_t(size));\n        if (!newMem) throw std::bad_alloc();\n\n    } else {\n\n        std::free(mem);\n    }\n#endif\n'), ('utlib/src/storage/BackedBuffer.cpp', 'BackedBuffer::dealloc()\n{\n    std::free(mem);\n', 'BackedBuffer::dealloc()\n{\n#ifdef _WIN32\n    vitrineRelease(mem); // Vitrine: see vitrineReserve()\n#else\n    std::free(mem);\n#endif\n'), ('utlib/src/storage/BackedBuffer.cpp', "    // Bytes up to 'covered' come from the file, the rest is zero\n    auto covered = std::clamp(fileBytes, begin, end);\n", "#ifdef _WIN32\n    vitrineCommit(mem + begin, end - begin); // Vitrine: see vitrineReserve()\n#endif\n\n    // Bytes up to 'covered' come from the file, the rest is zero\n    auto covered = std::clamp(fileBytes, begin, end);\n"), ('utlib/include/utl/storage/BackedBuffer.h', '    bool backed() const { return !file.empty(); }\n', '    bool backed() const { return !file.empty(); }\n\n    // Vitrine: calls f(offset, bytes, length) for each modified page, in order (for a snapshot of what was written)\n    template <class F>\n    void vitrineForEachDirtyPage(F &&f) const\n    {\n        for (isize p = 0; p < isize(pages.size()); p++) {\n            if (pages[p] == Page::Dirty) f(p * pageSize, (const u8 *)(mem + p * pageSize), std::min(pageSize, bytes - p * pageSize));\n        }\n    }\n'), ('rvlib/Images/BinaryImage.h', '    void init(const class LinearDevice& device);\n\nprotected:\n', "    void init(const class LinearDevice& device);\n\n    // Vitrine: the pages written since the image was opened (see utl::BackedBuffer::vitrineForEachDirtyPage)\n    template <class F>\n    void vitrineForEachDirtyPage(F &&f) const { data.vitrineForEachDirtyPage(std::forward<F>(f)); }\n\n    // Vitrine: never write the file back, whatever is asked (the user's own image stays as it was)\n    void vitrineSetReadOnly() { data.readOnly = true; }\n\nprotected:\n"), ('Peripherals/Drive/HardDrive.h', '    fs::path imagePath() const { return image ? image->path : fs::path(); }\n', '    fs::path imagePath() const { return image ? image->path : fs::path(); }\n\n    // Vitrine: the disk itself (nullptr if there is none), for the pages written to a file-backed one\n    HDFFile *vitrineImage() const { return image.get(); }\n')]

# Vitrine: how often a file-backed disk has been written, so its changes are saved when there are new ones.
WRITE_COUNT_PATCHES = [
    ('utlib/include/utl/storage/BackedBuffer.h',
     '    isize dirtyPages = 0;\n\n\n    //\n    // Initializing\n',
     '    isize dirtyPages = 0;\n\n    // Vitrine: writable views handed out since the buffer was made (see vitrineWrites)\n    u64 vitrineWriteCount = 0;\n\n\n    //\n    // Initializing\n'),
    ('utlib/include/utl/storage/BackedBuffer.h',
     '    // Vitrine: calls f(offset, bytes, length) for each modified page',
     '    // Vitrine: goes up with each write, so a caller can tell that something new was written\n    u64 vitrineWrites() const { return vitrineWriteCount; }\n\n    // Vitrine: calls f(offset, bytes, length) for each modified page'),
    ('utlib/src/storage/BackedBuffer.cpp',
     '    load(offset, len);\n\n    if (len) {\n\n        for (auto p',
     '    load(offset, len);\n\n    if (len) {\n\n        vitrineWriteCount++; // Vitrine\n        for (auto p'),
    ('rvlib/Images/BinaryImage.h',
     '    // Vitrine: never write the file back',
     '    // Vitrine: see utl::BackedBuffer::vitrineWrites\n    u64 vitrineWrites() const { return data.vitrineWrites(); }\n\n    // Vitrine: never write the file back'),
]

# Vitrine: the display window, for cropping the borders.
VIEWPORT_PATCHES = [
    ('Components/Denise/DeniseDebugger.h',
     'public:\n    \n    using SubComponent::SubComponent;\n\n    DeniseDebugger& operator= ',
     "public:\n    \n    using SubComponent::SubComponent;\n\n    // Vitrine: the display window over the last frame's lines that showed bitplanes, for cropping the borders (empty if\n    // none did). latchedMaxViewPort also has windows nothing was drawn in: Kickstart's copper list opens one from line 5\n    // to 320 at the top of each frame, before the view's own.\n    ViewPortInfo vitrineViewPort() const { return vitrineLatched; }\n\n    // Vitrine: called at the end of each line that showed bitplanes\n    void vitrineRecordLine(isize vpos, isize hstrt, isize hstop)\n    {\n        auto &w = vitrineWindow;\n        bool first = w.vstop == 0;\n        w.hstrt = first ? hstrt : std::min(w.hstrt, hstrt);\n        w.hstop = first ? hstop : std::max(w.hstop, hstop);\n        w.vstrt = first ? vpos : std::min(w.vstrt, vpos);\n        w.vstop = std::max(w.vstop, vpos + 1);\n    }\n\nprivate:\n\n    ViewPortInfo vitrineWindow = { };\n    ViewPortInfo vitrineLatched = { };\n\npublic:\n\n    DeniseDebugger& operator= "),
    ('Components/Denise/DeniseDebugger.cpp',
     'DeniseDebugger::vsyncHandler()\n{\n',
     'DeniseDebugger::vsyncHandler()\n{\n    vitrineLatched = vitrineWindow; // Vitrine\n    vitrineWindow = { };\n\n'),
    ('Components/Denise/Denise.cpp',
     '    // Close the display window again (BPL1DAT reopens it)\n',
     '    // Vitrine: note the display window of a line that showed bitplanes\n    if (bplDatBegin != PIXEL_CNT) debugger.vitrineRecordLine(vpos, hstrt, hstop);\n\n    // Close the display window again (BPL1DAT reopens it)\n'),
]

# Vitrine: direct SCSI commands on the hard drive controller (PFS3's PDS\\3 uses nothing else).
SCSI_PATCHES = [('Components/Zorro/HdController.cpp', '    u16(IoCommand::NSD_TD_FORMAT64),\n    0\n};', '    u16(IoCommand::NSD_TD_FORMAT64),\n    u16(IoCommand::HD_SCSICMD), // Vitrine\n    0\n};'), ('Components/Zorro/HdController.cpp', '        case IoCommand::RESET:\n        case IoCommand::UPDATE:\n        case IoCommand::CLEAR:\n        case IoCommand::STOP:\n        case IoCommand::START:\n        case IoCommand::FLUSH:\n        case IoCommand::TD_MOTOR:', '        case IoCommand::HD_SCSICMD:\n        {\n            /* Vitrine: direct SCSI (scsidisk.h\'s SCSICmd at io_Data), the commands a file system sends a disk\n             * (PFS3\'s "PDS\\3" talks to the drive in nothing else): reading, writing, the capacity and the\n             * inquiry. Anything else ends in CHECK CONDITION, as on a disk that doesn\'t know the command.\n             */\n            auto rd8 = [&](u32 a) { return u8(mem.spypeek8 <Accessor::CPU> (a)); };\n            auto rd16 = [&](u32 a) { return u16(mem.spypeek16 <Accessor::CPU> (a)); };\n            auto rd32 = [&](u32 a) { return u32(rd16(a)) << 16 | rd16(a + 2); };\n\n            u32 data = rd32(addr + 0), dataLength = rd32(addr + 4), command = rd32(addr + 12);\n            u16 commandLength = rd16(addr + 16);\n            u8 cdb[16] = { };\n            for (isize i = 0; i < std::min<isize>(commandLength, 16); i++) cdb[i] = rd8(command + u32(i));\n\n            auto &geo = drive.getGeometry();\n            auto blocks = i64(geo.numBlocks());\n            auto bsize = i64(geo.bsize);\n            u8 status = 0;\n            u32 done = 0;\n\n            auto transfer = [&](i64 lba, i64 count, bool write) {\n                if (lba < 0 || count < 0 || lba + count > blocks || count * bsize > i64(dataLength)) { status = 2; return; }\n                auto err = write ? drive.write(lba * bsize, count * bsize, data) : drive.read(lba * bsize, count * bsize, data);\n                if (err) status = 2; else done = u32(count * bsize);\n            };\n            auto reply = [&](const u8 *bytes, isize len) {\n                len = std::min<isize>(len, isize(dataLength));\n                for (isize i = 0; i < len; i++) mem.patch(data + u32(i), bytes[i]);\n                done = u32(len);\n            };\n\n            switch (cdb[0]) {\n\n                case 0x00: break;                                   // TEST UNIT READY\n                case 0x1B: case 0x1E: case 0x35: break;             // START STOP, PREVENT ALLOW, SYNCHRONIZE CACHE\n                case 0x03: { u8 sense[18] = { 0x70 }; reply(sense, 18); break; } // REQUEST SENSE: no error\n                case 0x12:                                          // INQUIRY\n                {\n                    u8 inq[36] = { 0x00, 0x00, 0x02, 0x02, 31 };\n                    std::memcpy(inq + 8, "VITRINE HARD FILE       1.0 ", 28);\n                    reply(inq, 36);\n                    break;\n                }\n                case 0x25:                                          // READ CAPACITY (10)\n                {\n                    auto last = u32(std::min<i64>(blocks - 1, 0xFFFFFFFF));\n                    u8 cap[8] = { u8(last >> 24), u8(last >> 16), u8(last >> 8), u8(last),\n                                  u8(bsize >> 24), u8(bsize >> 16), u8(bsize >> 8), u8(bsize) };\n                    reply(cap, 8);\n                    break;\n                }\n                case 0x08: case 0x0A:                               // READ (6), WRITE (6)\n                {\n                    i64 lba = i64(cdb[1] & 0x1F) << 16 | i64(cdb[2]) << 8 | cdb[3];\n                    transfer(lba, cdb[4] ? cdb[4] : 256, cdb[0] == 0x0A);\n                    break;\n                }\n                case 0x28: case 0x2A:                               // READ (10), WRITE (10)\n                {\n                    i64 lba = i64(cdb[2]) << 24 | i64(cdb[3]) << 16 | i64(cdb[4]) << 8 | cdb[5];\n                    transfer(lba, i64(cdb[7]) << 8 | cdb[8], cdb[0] == 0x2A);\n                    break;\n                }\n                case 0x88: case 0x8A:                               // READ (16), WRITE (16)\n                {\n                    i64 lba = 0, count = 0;\n                    for (isize i = 2; i < 10; i++) lba = lba << 8 | cdb[i];\n                    for (isize i = 10; i < 14; i++) count = count << 8 | cdb[i];\n                    transfer(lba, count, cdb[0] == 0x8A);\n                    break;\n                }\n                default:\n\n                    logmsg(LOG_HDR, "Unsupported SCSI command: %02x\\n", cdb[0]);\n                    status = 2;\n            }\n\n            mem.patch(addr + 8, done);                              // scsi_Actual\n            mem.patch(addr + 18, commandLength);                    // scsi_CmdActual\n            mem.patch(addr + 21, status);                           // scsi_Status\n            mem.patch(addr + 28, u16(0));                           // scsi_SenseActual\n            if (status) error = 45;                                 // HFERR_BadStatus\n            actual = 30;                                            // sizeof(struct SCSICmd)\n            break;\n        }\n\n        case IoCommand::RESET:\n        case IoCommand::UPDATE:\n        case IoCommand::CLEAR:\n        case IoCommand::STOP:\n        case IoCommand::START:\n        case IoCommand::FLUSH:\n        case IoCommand::TD_MOTOR:'), ('Components/Zorro/HdControllerTypes.h', '    HD_SCSICMD,         // 28 (not supported)\n', '    HD_SCSICMD,         // 28 (Vitrine: supported, see HdController::processCmd)\n')]

# Vitrine: autoconfig boards unconfigure on every reset, soft ones included.
RESET_PATCHES = [('Components/Paula/Paula.cpp', '    // This should not be needed...\n    // cpu.setIPL(0);\n    assert(cpu.getIPL() == 0);\n', "    // Vitrine: a reset clears Paula's interrupt requests, so the CPU's interrupt lines go low (a soft reset, from the\n    // Reset key or a RESET instruction, can come while one is asserted: the assertion this replaces then fired)\n    cpu.setIPL(0);\n"), ('Components/Zorro/HdController.cpp', '        // Set initial state\n        state = pluggedIn() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n        resetHdcState();\n        \n        // Wipe out previously recorded usage information\n        _metrics = {};\n    }\n}\n', "        // Wipe out previously recorded usage information\n        _metrics = {};\n    }\n\n    // Set initial state (Vitrine: on a soft reset too (the RESET instruction and the keyboard's reset pull the reset line, and every autoconfig board unconfigures: a reboot, as LoadModule's, finds it again))\n    state = pluggedIn() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n    resetHdcState();\n}\n"), ('Components/Zorro/DiagBoard.cpp', '        mem.patchExpansionLib();\n\n        // Set initial state\n        state = pluggedIn() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n    }\n}\n', "        mem.patchExpansionLib();\n    }\n\n    // Set initial state (Vitrine: on a soft reset too (the RESET instruction and the keyboard's reset pull the reset line, and every autoconfig board unconfigures: a reboot, as LoadModule's, finds it again))\n    state = pluggedIn() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n}\n"), ('Components/Zorro/RamExpansion.cpp', '    if (hard) {\n\n        // Enter autoconfig state, if FastRam should be emulated\n        state = mem.fastRamSize() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n    }\n', "    // Enter autoconfig state, if FastRam should be emulated (Vitrine: on a soft reset too (the RESET instruction and the keyboard's reset pull the reset line, and every autoconfig board unconfigures: a reboot, as LoadModule's, finds it again))\n    state = mem.fastRamSize() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n"), ('Components/Zorro/Z3RamExpansion.cpp', '    if (hard) {\n\n        // Enter autoconfig state, if Zorro III RAM should be emulated\n        state = mem.z3RamSize() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n    }\n', "    // Enter autoconfig state, if Zorro III RAM should be emulated (Vitrine: on a soft reset too (the RESET instruction and the keyboard's reset pull the reset line, and every autoconfig board unconfigures: a reboot, as LoadModule's, finds it again))\n    state = mem.z3RamSize() ? BoardState::AUTOCONF : BoardState::SHUTUP;\n")]

# Vitrine: a hook before each instruction, for the Amiga core's exec hook and trace logger.
STEP_HOOK_PATCHES = [('Components/CPU/Moira/Moira.cpp', '        //\n        // Fast path: Call the instruction handler and return\n        //\n\n        try {\n            (this->*exec[queue.ird])(queue.ird);', '        //\n        // Fast path: Call the instruction handler and return\n        //\n\n        // Vitrine: see Moira.h\n        if (vitrineStepHook) {\n            vitrineStepHook(vitrineStepContext, reg.pc0, reg.sp, vitrineInterrupted);\n            vitrineInterrupted = false;\n        }\n\n        try {\n            (this->*exec[queue.ird])(queue.ird);'), ('Components/CPU/Moira/Moira.h', '    void reset();\n', "    void reset();\n\n    // Vitrine: while set, called before each instruction runs with its address, the stack pointer and whether an\n    // interrupt has just been taken (this is its handler's first instruction): the Amiga core's exec and step hooks\n    // and its trace logger. Not part of the state, never set by the machine itself.\n    void (*vitrineStepHook)(void *context, u32 pc, u32 sp, bool interrupt) = nullptr;\n    void *vitrineStepContext = nullptr;\n    bool vitrineInterrupted = false;\n"), ('Components/CPU/Moira/Moira.cpp', '        // If logging is enabled, record the executed instruction\n        if (flags & LOGGING) {', '        // Vitrine: see Moira.h\n        if (vitrineStepHook) {\n            vitrineStepHook(vitrineStepContext, reg.pc0, reg.sp, vitrineInterrupted);\n            vitrineInterrupted = false;\n        }\n\n        // If logging is enabled, record the executed instruction\n        if (flags & LOGGING) {')]

# Vitrine: the step hook learns that an interrupt has just been taken.
IRQ_STEP_PATCHES = [('Components/CPU/Moira/Moira.cpp', '        // Trigger interrupt\n        execInterrupt(reg.ipl);\n', '        // Trigger interrupt\n        execInterrupt(reg.ipl);\n        vitrineInterrupted = true; // Vitrine: see Moira.h\n')]

A3000_FPU_TIMING = r'''/* Vitrine: the time a 68882 takes, which is charged when the CPU opens the dialog (MC68881/MC68882 User's Manual, 1987,
 * tables 8-1, 8-3, 8-6 and 8-7: a cached instruction, both chips on one clock, the RAM's wait states added by the bus).
 * An arithmetic instruction holds the CPU for all but its tail, during which the coprocessor works on alone and the
 * next one may start: they overlap by the shorter of the one's tail and the other's head. An FMOVE runs wholly
 * beside the tail of the one before it. A conditional instruction, FMOVEM and FSAVE wait for the coprocessor to finish.
 */
void
Moira::vitrineFpuTime(u16 opcode, CIR cir)
{
    // The instructions from register to register: their time and their tail, by command (0 is a reserved one)
    struct Timing { u16 total; u16 tail; bool dyadic; };
    static constexpr Timing timings[0x40] = {
        {  21,   0, false }, {  58,  37, false }, { 690, 669, false }, {  58,  37, false },  // FMOVE FINT FSINH FINTRZ
        { 110,  89, false }, { 110,  89, false }, { 574, 553, false }, { 574, 553, false },  // FSQRT - FLOGNP1 -
        { 548, 527, false }, { 664, 643, false }, { 406, 385, false }, { 406, 385, false },  // FETOXM1 FTANH FATAN -
        { 584, 563, false }, { 696, 675, false }, { 394, 373, false }, { 476, 455, false },  // FASIN FATANH FSIN FTAN
        { 500, 479, false }, { 570, 549, false }, { 570, 549, false }, { 570, 549, false },  // FETOX FTWOTOX FTENTOX -
        { 528, 507, false }, { 584, 563, false }, { 584, 563, false }, { 584, 563, false },  // FLOGN FLOG10 FLOG2 -
        {  38,  17, false }, { 610, 589, false }, {  38,  17, false }, {  38,  17, false },  // FABS FCOSH FNEG -
        { 628, 607, false }, { 394, 373, false }, {  48,  27, false }, {  34,  13, false },  // FACOS FCOS FGETEXP FGETMAN
        { 108,  87, true  }, {  75,  54, true  }, {  56,  35, true  }, {  76,  55, true  },  // FDIV FMOD FADD FMUL
        {  74,  53, true  }, { 105,  84, true  }, {  46,  25, true  }, {  64,  43, true  },  // FSGLDIV FREM FSCALE FSGLMUL
        {  56,  35, true  }, {  56,  35, true  }, {  56,  35, true  }, {  56,  35, true  },  // FSUB
        {  56,  35, true  }, {  56,  35, true  }, {  56,  35, true  }, {  56,  35, true  },
        { 454, 433, false }, { 454, 433, false }, { 454, 433, false }, { 454, 433, false },  // FSINCOS
        { 454, 433, false }, { 454, 433, false }, { 454, 433, false }, { 454, 433, false },
        {  38,  17, true  }, {  38,  17, true  }, {  36,  15, false }, {  36,  15, false },  // FCMP - FTST -
        {  38,  17, true  }, {  38,  17, true  }, {  38,  17, true  }, {  38,  17, true  }
    };
    // By source or destination format: long, single, extended, packed, word, double, byte
    static constexpr int heads[8] = { 21, 30, 42, 13, 21, 36, 21, 13 };
    static constexpr int added[8] = { 30, 13, 25, 855, 30, 19, 30, 855 };
    static constexpr int stored[8] = { 110, 38, 50, 2006, 110, 44, 110, 2020 };
    static constexpr int loaded[8] = { 48, 34, 46, 891, 48, 40, 48, 891 };
    // By addressing mode
    static constexpr int addressing[8] = { 0, 0, 2, 6, 6, 2, 4, 2 };

    int total = 0, head = 6, tail = 0;
    bool concurrent = false;
    const u16 ext = queue.irc;
    const int mode = (opcode >> 3) & 7;

    if (cir == CIR::CONDITION) {

        total = 18; // FNOP and a branch that isn't taken; a taken one is two cycles longer

    } else if (cir != CIR::COMMAND) {

        total = 100; // FSAVE and FRESTORE, with an idle state's frame

    } else {

        const int format = (ext >> 10) & 7;
        const int command = ext & 0x3F;

        switch (ext >> 13) {

            case 0b000:

                total = timings[command].total;
                tail = timings[command].tail;
                head = command ? 17 : 21;
                concurrent = command == 0;
                break;

            case 0b010:

                if (format == 7) {

                    total = 32; // FMOVECR
                    head = 10;

                } else if (command == 0) {

                    total = loaded[format];
                    head = format == 0 || format == 4 || format == 6 ? 21 : total;
                    tail = format == 3 ? 809 : head == 21 ? 8 : 0;
                    concurrent = tail == 0;

                } else {

                    const bool integer = heads[format] == 21;
                    total = timings[command].total + added[format] + (integer && timings[command].dyadic ? 8 : 0);
                    tail = timings[command].tail + (format == 3 ? 794 : !integer ? 3 : timings[command].dyadic ? 19 : 11);
                    head = heads[format];
                }
                if (mode == 0) total -= 5;
                break;

            case 0b011:

                total = stored[format] - (mode == 0 ? 2 : 0);
                head = heads[format] == 21 || format == 3 || format == 7 ? 0 : total;
                concurrent = head != 0;
                break;

            case 0b100:
            case 0b101: {

                const int count = ((ext >> 12) & 1) + ((ext >> 11) & 1) + ((ext >> 10) & 1);
                total = count > 1 ? 29 + 6 * count : 35;
                break;
            }
            case 0b110:
            case 0b111: {

                const bool dynamic = ext & 0x0800;
                const u32 list = dynamic ? readD<Long>((ext >> 4) & 7) : ext;
                int count = 0;
                for (int i = 0; i < 8; i++) count += (list >> i) & 1;
                total = ((ext & 0x2000) ? 39 + 25 * count : 37 + 31 * count) + (dynamic ? 14 : 0);
                break;
            }
            default:
                return; // a reserved command: a line-F exception
        }
        total += mode == 7 ? ((opcode & 7) == 4 ? 0 : (opcode & 7) == 1 ? 4 : 2) : addressing[mode];
    }

    const i64 overlap = concurrent ? vitrineFpuTail : vitrineFpuTail < head ? vitrineFpuTail : head;
    const i64 begin = vitrineFpuReady - overlap > clock ? vitrineFpuReady - overlap : clock;
    const i64 end = begin + total;

    if (concurrent) {
        vitrineFpuReady = vitrineFpuReady > end ? vitrineFpuReady : end;
        vitrineFpuTail = vitrineFpuReady - end;
    } else {
        vitrineFpuReady = end;
        vitrineFpuTail = tail;
    }
    sync(int(end - (concurrent ? 0 : tail) - clock));
}

'''

# Vitrine: the A3000: a CPU on its own clock, the SDMAC's bank to Vitrine's device, Fat Gary's bus timeout and Ramsey's
# timing (after the A3000+ System Specification, Dave Haynie, Commodore, 1991).
A3000_PATCHES = [
    ('Components/RTC/RTC.h',
     '    i64 vitrineStart = 0;\n',
     '    i64 vitrineStart = 0;\n\n'
     '    // Vitrine: the A3000\'s RP5C01 as its battery keeps it between uses: in 24-hour mode with the leap-year counter\n'
     '    // right. Kickstart sets the clock back to 1978 when it finds it in 12-hour mode.\n'
     '    bool vitrineBatteryKept = false;\n'),
    ('Components/RTC/RTC.cpp',
     """                reg[0][0xD] = 0b1000;
                reg[0][0xE] = 0b0000;
                reg[0][0xF] = 0b0000;
""",
     """                reg[0][0xD] = 0b1000;
                reg[0][0xE] = 0b0000;
                reg[0][0xF] = 0b0000;

                if (vitrineBatteryKept) { // Vitrine

                    reg[1][0xA] = 0b0001;
                    reg[1][0xB] = (u8)(vitrineUtc((time_t)vitrineStart).tm_year % 4);
                }
"""),
    ('Components/RTC/RTC.cpp',
     'void\nRTC::operator << (SerResetter &worker)\n',
     '// Vitrine: defined below\nstatic std::tm vitrineUtc(time_t time);\n\nvoid\nRTC::operator << (SerResetter &worker)\n'),
    ('Components/RTC/RTC.cpp',
     '    reg[0][0x6] = (u8)(t->tm_yday / 7);\n',
     '    reg[0][0x6] = (u8)(vitrineBatteryKept ? t->tm_wday : t->tm_yday / 7); // Vitrine: the day of the week\n'),
    ('Components/RTC/RTC.cpp',
     '    if (t->tm_hour > 12 && GET_BIT(reg[0][10], 0) == 0) {\n',
     '    // (Vitrine: the mode bit is in the alarm bank)\n'
     '    if (t->tm_hour > 12 && GET_BIT(reg[vitrineBatteryKept ? 1 : 0][10], 0) == 0) {\n'),
    ('Components/CPU/Moira/Moira.cpp',
     'void\nMoira::notifyCPCycle(u16 opcode, CIR cir)\n{\n',
     A3000_FPU_TIMING
     + 'void\nMoira::notifyCPCycle(u16 opcode, CIR cir)\n{\n    if (vitrineFpuTiming) vitrineFpuTime(opcode, cir); // Vitrine\n\n'),
    ('Components/CPU/Moira/Moira.h',
     '    void notifyCPCycle(u16 opcode, CIR cir);\n',
     '    void notifyCPCycle(u16 opcode, CIR cir);\n\n'
     '    // Vitrine: lets the time pass that an external FPU takes for a line-F instruction\n'
     '    void vitrineFpuTime(u16 opcode, CIR cir);\n\n'
     'public:\n\n'
     "    // Vitrine: whether it does (only where the host asks), and the 68882's work: the clock at which it is done, and\n"
     '    // for how long before that it takes the next instruction. Not in the snapshot: the host keeps the two.\n'
     '    bool vitrineFpuTiming = false;\n    i64 vitrineFpuReady = 0;\n    i64 vitrineFpuTail = 0;\n\n'
     'private:\n'),
    ('Components/CPU/Moira/MoiraExceptions_cpp.h',
     '            throw *df;\n        }\n\n    } catch (const DoubleFault &) {\n',
     '            throw *df;\n        }\n\n'
     '    // Vitrine: any fault on the way to the handler of a fault (an odd vector, a bus error) is a double fault\n'
     '    } catch (const std::exception &) {\n'),
    ('Components/CPU/Moira/Moira.cpp',
     '                execException(M68kException::TRACE);\n                goto done;\n',
     '                // Vitrine: which may fault itself\n'
     '                try {\n                    execException(M68kException::TRACE);\n'
     '                } catch (const std::exception &exc) {\n                    processException(exc);\n                }\n'
     '                goto done;\n'),
    ('Components/CPU/CPU.h',
     '    // Resynchronizes an overclocked CPU with the Agnus clock\n    void resyncOverclockedCpu();\n',
     '    // Resynchronizes an overclocked CPU with the Agnus clock\n    void resyncOverclockedCpu();\n\n'
     "    /* Vitrine: the clock of a CPU that is not locked to the chipset's (the A3000's 16 or 25 MHz) in Hz, 0 on the\n"
     '     * other machines. While it is set, it takes the place of the overclocking factor (which must be non-zero), and\n'
     "     * the A3000's bus timing applies. Not part of the snapshot: the machine is always built with it.\n"
     '     */\n    i64 vitrineHz = 0;\n    i64 vitrineDmaHz = 1; // the DMA cycles in a second, which it is measured against\n\n'
     '    // Vitrine: set while the cache fills the rest of a line in burst mode\n    bool vitrineBurst = false;\n\n'
     '    // Vitrine: holds up the CPU for some of its own cycles (wait states, another bus master)\n'
     '    void vitrineStall(i64 cycles) { if (vitrineHz) debt += cycles * vitrineDmaHz; }\n'),
    ('Components/CPU/CPU.cpp',
     '        auto microCyclesPerCycle = 2 * cpu->config.overclocking;\n',
     '        // Vitrine: or, for a CPU with a clock of its own, that clock (see CPU.h)\n'
     '        const i64 microCyclesPerCycle = cpu->vitrineHz ? cpu->vitrineHz : 2 * cpu->config.overclocking;\n'
     '        const i64 vitrineStep = cpu->vitrineHz ? cpu->vitrineDmaHz : 1;\n'),
    ('Components/CPU/CPU.cpp',
     '        cpu->debt += cycles;\n\n        while (cpu->debt >= microCyclesPerCycle) {\n',
     '        cpu->debt += cycles * vitrineStep; // Vitrine\n\n        while (cpu->debt >= microCyclesPerCycle) {\n'),
    ('Components/CPU/CPU.cpp',
     'bool\nMoira::acceptsTasWrite(u32 addr) const\n',
     '// Vitrine: see MoiraInterface.h\nbool\nMoira::vitrineBurstAcknowledged(u32 addr) const\n{\n'
     '    return mem.vitrineBurstAcknowledged(addr);\n}\n\n'
     '// Vitrine: see MoiraInterface.h\nvoid\nMoira::vitrineSetBurst(bool value)\n{\n'
     '    ((CPU *)this)->vitrineBurst = value;\n}\n\n'
     'bool\nMoira::acceptsTasWrite(u32 addr) const\n'),
    ('Components/CPU/Moira/MoiraInterface.h',
     'MOIRA_DEFAULT(bool ciin(u32 addr) const, return false;)\n',
     'MOIRA_DEFAULT(bool ciin(u32 addr) const, return false;)\n\n'
     '/// Vitrine: whether the addressed device acknowledges a 68030 cache burst (CBACK), and the start and end of one\n'
     'MOIRA_DEFAULT(bool vitrineBurstAcknowledged(u32 addr) const, return true;)\n'
     'MOIRA_DEFAULT(void vitrineSetBurst(bool value), )\n'),
    ('Components/CPU/Moira/Cache/Cache.cpp',
     """        // An aligned longword write creates an entry
        insert(addr, supervisor, value);
    }
""",
     """        // An aligned longword write creates an entry
        insert(addr, supervisor, value);

    } else if (writeAllocate && !ci && !full) {

        /* Vitrine: any other write that misses clears the entry's valid bit (MC68030 User's Manual, 6.1.2.1).
         * The tag holds the function code, so the entry may be this very longword as read in the other mode:
         * exec's Wait() writes the task's state in user mode and an interrupt's Signal() reads it in supervisor mode.
         */
        invalidate(addr);
    }
"""),
    ('Components/CPU/Moira/Cache/Cache.cpp',
     '    for (int i = 0; i < 3; i++) {\n\n        lw = (lw + 1) & 3;\n        insert(lbase + 4 * lw, supervisor, moira.read32((pbase + 4 * lw) & moira.getAddrMask()));\n    }\n',
     '    moira.vitrineSetBurst(true); // Vitrine\n'
     '    for (int i = 0; i < 3; i++) {\n\n        lw = (lw + 1) & 3;\n        insert(lbase + 4 * lw, supervisor, moira.read32((pbase + 4 * lw) & moira.getAddrMask()));\n    }\n'
     '    moira.vitrineSetBurst(false); // Vitrine\n'),
    ('Components/CPU/Moira/Cache/Cache.cpp',
     '(moira.reg.cacr & CACR::IBE) && portSize(moira.dsack(phys)) == 4;',
     '(moira.reg.cacr & CACR::IBE) && portSize(moira.dsack(phys)) == 4 && moira.vitrineBurstAcknowledged(phys); // Vitrine'),
    ('Components/CPU/Moira/Cache/Cache.cpp',
     '(moira.reg.cacr & CACR::DBE) && portSize(moira.dsack(phys)) == 4;',
     '(moira.reg.cacr & CACR::DBE) && portSize(moira.dsack(phys)) == 4 && moira.vitrineBurstAcknowledged(phys); // Vitrine'),
    ('Components/Memory/Memory.h',
     '    VitrineBusDevice *vitrineDc8 = nullptr;',
     "    VitrineBusDevice *vitrineSdmac = nullptr; // 0xDD0000-0xDDFFFF (the A3000's SCSI); nullptr: vAmiga's stub\n"
     '    void (*vitrineSdmacReset)(void *context) = nullptr; // its reset line (a power-on, the RESET instruction)\n\n'
     "    // Vitrine: the A3000's bus. Whether a 68030 burst is acknowledged there (Ramsey's RAM only, when its BURST bit is\n"
     "    // set), the wait states of a CPU access to Ramsey's RAM and to the ROMs, and Fat Gary's timeout of an access\n"
     '    // that nothing answers. Nothing on the other machines.\n'
     '    bool vitrineBurstAcknowledged(u32 addr) const;\n'
     '    void vitrineRamWait(bool write);\n'
     '    void vitrineRomWait();\n'
     '    void vitrineTimeout(u32 addr);\n\n'
     '    VitrineBusDevice *vitrineDc8 = nullptr;'),
    ('Components/Memory/Memory.cpp',
     'bool\nMemory::ciin(u32 addr) const\n{\n',
     '// Vitrine: see Memory.h\nbool\nMemory::vitrineBurstAcknowledged(u32 addr) const\n{\n'
     '    if (!cpu.vitrineHz) return true;\n'
     '    return (addr >> 24) && getHiMemSrc(addr) == MemSrc::MOBO && ramsey.vitrineBurst();\n}\n\n'
     "/* Vitrine: Ramsey's cycle is five clocks, and two for each longword of a burst after the first. Moira counts two of\n"
     ' * the clocks of a cycle itself, and none of the rest of a burst. The 68030 goes on while a write is finished, and\n'
     " * with the longword it asked for while the rest of the line comes, which is charged at half its time: SysInfo's\n"
     " * Dhrystones, whose loop doesn't fit in the instruction cache, then come out at its own A3000/25's figure.\n */\n"
     'void\nMemory::vitrineRamWait(bool write)\n{\n'
     '    cpu.vitrineStall(cpu.vitrineBurst || write ? 1 : 3);\n}\n\n'
     '// Vitrine: the ROMs answer in 280 ns, seven clocks at 25 MHz\n'
     'void\nMemory::vitrineRomWait()\n{\n    if (cpu.vitrineHz) cpu.vitrineStall(cpu.vitrineHz * 7 / 25000000 - 2);\n}\n\n'
     '/* Vitrine: nothing answers an access, and Fat Gary ends it: after 9 us as if something had (the power-on state), or\n'
     ' * with a bus error once the operating system has set its TIMEOUT bit. The bus error comes after 250 ms on the\n'
     ' * machine, and after 9 us here.\n */\n'
     'void\nMemory::vitrineTimeout(u32 addr)\n{\n'
     '    if (!cpu.vitrineHz || (addr >> 16) == 0xFF00) return; // Buster answers for the Zorro III autoconfig space\n\n'
     '    // Buster turns an access to the 16 MB of the Zorro II bus into a 68000 cycle, which the bus ends by itself\n'
     '    const u32 bank = addr >> 16;\n'
     '    if (bank < 0x100 && !(bank >= 0xB8 && bank < 0xC0) && !(bank >= 0xD8 && bank < 0xE0)) {\n\n'
     '        cpu.vitrineStall(cpu.vitrineHz * 6 / 10000000);\n        return;\n    }\n\n'
     '    cpu.vitrineStall(cpu.vitrineHz * 9 / 1000000);\n'
     '    if (fatGary.vitrineBusErrors()) throw moira::BusError(addr);\n}\n\n'
     'bool\nMemory::ciin(u32 addr) const\n{\n'),
    ('Components/Memory/Memory.cpp',
     'template<> u8\nMemory::peek8 <Accessor::CPU, MemSrc::NONE> (u32 addr)\n{\n',
     'template<> u8\nMemory::peek8 <Accessor::CPU, MemSrc::NONE> (u32 addr)\n{\n    vitrineTimeout(addr); // Vitrine\n'),
    ('Components/Memory/Memory.cpp',
     'template<> u16\nMemory::peek16 <Accessor::CPU, MemSrc::NONE> (u32 addr)\n{\n',
     'template<> u16\nMemory::peek16 <Accessor::CPU, MemSrc::NONE> (u32 addr)\n{\n    vitrineTimeout(addr); // Vitrine\n'),
    ('Components/Memory/Memory.cpp',
     '    logmsg(LOG_MEM, "poke8(%x [NONE], %x)\\n", addr, value);\n    dataBus = value;\n',
     '    logmsg(LOG_MEM, "poke8(%x [NONE], %x)\\n", addr, value);\n    dataBus = value;\n    vitrineTimeout(addr); // Vitrine\n'),
    ('Components/Memory/Memory.cpp',
     '    logmsg(LOG_MEM, "poke16 <CPU> (%x [NONE], %x)\\n", addr, value);\n    dataBus = value;\n',
     '    logmsg(LOG_MEM, "poke16 <CPU> (%x [NONE], %x)\\n", addr, value);\n    dataBus = value;\n    vitrineTimeout(addr); // Vitrine\n'),
] + [
    ('Components/Memory/Memory.cpp',
     f'template<> u{bits}\nMemory::peek{bits} <Accessor::CPU, MemSrc::MOBO> (u32 addr)\n{{\n    ASSERT_MOBO_ADDR(addr);\n',
     f'template<> u{bits}\nMemory::peek{bits} <Accessor::CPU, MemSrc::MOBO> (u32 addr)\n{{\n    ASSERT_MOBO_ADDR(addr);\n    vitrineRamWait(false); // Vitrine\n')
    for bits in (8, 16, 32)
] + [
    ('Components/Memory/Memory.cpp',
     f'template <> void\nMemory::poke{bits} <Accessor::CPU, MemSrc::MOBO> (u32 addr, u{bits} value)\n{{\n    ASSERT_MOBO_ADDR(addr);\n',
     f'template <> void\nMemory::poke{bits} <Accessor::CPU, MemSrc::MOBO> (u32 addr, u{bits} value)\n{{\n    ASSERT_MOBO_ADDR(addr);\n    vitrineRamWait(true); // Vitrine\n')
    for bits in (8, 16, 32)
] + [
    ('Components/Memory/Memory.cpp',
     f'template<> u{bits}\nMemory::peek{bits} <Accessor::CPU, MemSrc::ROM> (u32 addr)\n{{\n    ASSERT_ROM_ADDR(addr);\n',
     f'template<> u{bits}\nMemory::peek{bits} <Accessor::CPU, MemSrc::ROM> (u32 addr)\n{{\n    ASSERT_ROM_ADDR(addr);\n    vitrineRomWait(); // Vitrine\n')
    for bits in (8, 16, 32)
] + [
    ('Components/Memory/Memory.cpp',
     '    dataBus = u16(sdmac.peek8(addr));\n',
     '    dataBus = u16(vitrineSdmac ? vitrineSdmac->read8(vitrineSdmac->context, addr) : sdmac.peek8(addr)); // Vitrine\n'),
    ('Components/Memory/Memory.cpp',
     '    dataBus = sdmac.peek16(addr);\n',
     '    dataBus = vitrineSdmac ? vitrineSdmac->read16(vitrineSdmac->context, addr) : sdmac.peek16(addr); // Vitrine\n'),
    ('Components/Memory/Memory.cpp',
     '    return sdmac.spypeek16(addr);\n',
     '    if (vitrineSdmac) return 0; // Vitrine: not read by the debugger\n    return sdmac.spypeek16(addr);\n'),
    ('Components/Memory/Memory.cpp',
     '    sdmac.poke8(addr, value);\n',
     '    if (vitrineSdmac) { vitrineSdmac->write8(vitrineSdmac->context, addr, value); return; } // Vitrine\n'
     '    sdmac.poke8(addr, value);\n'),
    ('Components/Memory/Memory.cpp',
     '    sdmac.poke16(addr, value);\n',
     '    if (vitrineSdmac) { vitrineSdmac->write16(vitrineSdmac->context, addr, value); return; } // Vitrine\n'
     '    sdmac.poke16(addr, value);\n'),
    ('Components/Motherboard/FatGary/FatGary.h',
     '    // Checks whether Fat Gary is installed (decided by the motherboard)\n    bool isPresent() const;\n',
     '    // Checks whether Fat Gary is installed (decided by the motherboard)\n    bool isPresent() const;\n\n'
     "    // Vitrine: whether an access that nothing answers ends in a bus error (TIMEOUT set, and TOENB*, which is active\n"
     '    // low, not turning timeouts off)\n    bool vitrineBusErrors() const { return timeout && !toenb; }\n'),
    ('Components/Motherboard/FatGary/FatGary.cpp',
     '    bool flag = false;\n\n    switch (addr & 3) {\n',
     "    bool flag = false;\n\n    // Vitrine: the A3000's registers at 0xDE1000 are its ID (eight reads of 0xDE1002, all zeros) and no others\n"
     '    if (cpu.vitrineHz && (addr & 0x1000)) return 0x7F;\n\n    switch (addr & 3) {\n'),
    ('Components/Motherboard/FatGary/FatGary.cpp',
     '    logmsg(LOG_GRY, "poke8(%x, %02x)\\n", addr, value);\n',
     '    logmsg(LOG_GRY, "poke8(%x, %02x)\\n", addr, value);\n\n'
     '    // Vitrine: see spypeek8(); and COLDSTART, once cleared, stays so until the next power-on\n'
     '    if (cpu.vitrineHz && ((addr & 0x1000) || ((addr & 3) == 2 && !coldboot))) return;\n'),
    ('Components/Motherboard/Ramsey/Ramsey.h',
     '    // Returns the value of the revision register\n    u8 revisionId() const;\n',
     '    // Returns the value of the revision register\n    u8 revisionId() const;\n\n'
     "    // Vitrine: whether it runs 68030 bursts (the control register's BURST bit)\n"
     '    bool vitrineBurst() const { return control & 0x02; }\n'),
    ('Components/Motherboard/Ramsey/Ramsey.h',
     '    void _dump(Category category, std::ostream &os) const override;\n',
     '    void _dump(Category category, std::ostream &os) const override;\n    void _didReset(bool hard) override; // Vitrine\n'),
    ('Components/Motherboard/SuperDMAC/SuperDMAC.h',
     '    void _dump(Category category, std::ostream &os) const override;\n',
     '    void _dump(Category category, std::ostream &os) const override;\n    void _didReset(bool hard) override; // Vitrine\n'),
    ('Components/Motherboard/SuperDMAC/SuperDMAC.cpp',
     'bool\nSuperDMAC::isPresent() const\n',
     "// Vitrine: the reset line of Vitrine's own device in this one's place\n"
     'void\nSuperDMAC::_didReset(bool hard)\n{\n'
     '    if (mem.vitrineSdmacReset) mem.vitrineSdmacReset(mem.vitrineSdmac->context);\n}\n\n'
     'bool\nSuperDMAC::isPresent() const\n'),
    ('Components/Motherboard/Ramsey/Ramsey.cpp',
     'bool\nRamsey::isPresent() const\n',
     "/* Vitrine: at power-on the A3000's control register shows its jumper for the RAM chips' size (RAMSIZE: 1M x 4 chips\n"
     ' * for more than 4 MB) and RAMWIDTH set.\n */\n'
     'void\nRamsey::_didReset(bool hard)\n{\n'
     '    if (hard && cpu.vitrineHz) control = mem.moboRamSize() > MB(4) ? 0x18 : 0x10;\n}\n\n'
     'bool\nRamsey::isPresent() const\n'),
]

# The Amiga never opens the computer's own MIDI ports.
MIDI_PATCHES = [
    ('Ports/MidiManager.cpp',
     '#ifdef __APPLE__\n#define MIDI_SUPPORT\n#endif\n',
     "// Vitrine: no CoreMIDI on macOS either: the Amiga never reads the computer's MIDI ports, so a run repeats\n"),
    ('Ports/MidiManager.h',
     '#ifdef __APPLE__\n#include <CoreMIDI/CoreMIDI.h>\n#else\n',
     "// Vitrine: no CoreMIDI on macOS either: the Amiga never reads the computer's MIDI ports, so a run repeats\n#if 0\n#include <CoreMIDI/CoreMIDI.h>\n#else\n"),
]

# A cartridge on the CPU's bus, the Action Replay (src/cores/amiga/action_replay).
# A sync mark in the middle of a read
WORDSYNC_PATCHES = [('Components/Paula/DiskController/DiskController.cpp', '            dataRegCount = 0;\n            clearFifo();\n            setState(DriveDmaState::READ);\n        }\n',
                     '            dataRegCount = 0;\n            clearFifo();\n            setState(DriveDmaState::READ);\n\n        } else if (state == DriveDmaState::READ && GET_BIT(paula.adkcon, 10)) {\n\n            // Vitrine: with WORDSYNC, each sync mark begins a new word, and what there was of the last one is lost.\n            // Loaders that read a track across its gap count on it (Datastorm).\n            dataRegCount = 0;\n            if (fifoCount & 1) { fifo >>= 8; fifoCount--; }\n        }\n')]

CARTRIDGE_PATCHES = [('Components/Memory/Memory.h', "    VitrineBusDevice *vitrineDc8 = nullptr; // 0xDC8000-0xDCFFFF (the CDTV's battery-backed RAM)\n", "    VitrineBusDevice *vitrineDc8 = nullptr; // 0xDC8000-0xDCFFFF (the CDTV's battery-backed RAM)\n\n    /* Vitrine: a cartridge on the CPU's own bus (the Action Replay), asked before the memory is; nullptr: none. read\n     * and write return whether it answered. `nmi` holds the CPU's interrupt lines at level 7.\n     */\n    struct VitrineCartridge {\n        void *context;\n        bool (*read)(void *context, u32 addr, u16 &value);\n        bool (*look)(void *context, u32 addr, u16 &value); // for the debugger: changes nothing\n        bool (*write)(void *context, u32 addr, u16 value, bool upper, bool lower);\n        void (*interrupt)(void *context); // the CPU takes a level 7 interrupt\n        void (*custom)(void *context, u32 addr, u16 value); // a write to a custom register\n        bool nmi;\n    };\n    VitrineCartridge *vitrineCartridge = nullptr;\n    u8 vitrineIpl(u8 level) const { return vitrineCartridge && vitrineCartridge->nmi ? 7 : level; }\n"), ('Components/Memory/Memory.cpp', 'Memory::pokeCustom16(u32 addr, u16 value)\n{\n', 'Memory::pokeCustom16(u32 addr, u16 value)\n{\n    if (vitrineCartridge) vitrineCartridge->custom(vitrineCartridge->context, addr, value); // Vitrine\n\n'), ('Components/CPU/CPU.cpp', 'Moira::read8(u32 addr) const\n{\n', 'Moira::read8(u32 addr) const\n{\n    if (mem.vitrineCartridge) { // Vitrine\n        u16 v;\n        if (mem.vitrineCartridge->read(mem.vitrineCartridge->context, addr, v)) return u8(addr & 1 ? v : v >> 8);\n    }\n'), ('Components/CPU/CPU.cpp', 'Moira::read16(u32 addr) const\n{\n', 'Moira::read16(u32 addr) const\n{\n    if (mem.vitrineCartridge) { // Vitrine\n        u16 v;\n        if (mem.vitrineCartridge->read(mem.vitrineCartridge->context, addr, v)) return v;\n    }\n'), ('Components/CPU/CPU.cpp', 'Moira::read32(u32 addr) const\n{\n', 'Moira::read32(u32 addr) const\n{\n    if (mem.vitrineCartridge) return u32(read16(addr)) << 16 | read16(addr + 2); // Vitrine\n'), ('Components/CPU/CPU.cpp', '    auto result = mem.spypeek16<Accessor::CPU>(addr);\n', '    auto result = mem.spypeek16<Accessor::CPU>(addr);\n    if (mem.vitrineCartridge) mem.vitrineCartridge->look(mem.vitrineCartridge->context, addr, result); // Vitrine\n'), ('Components/CPU/CPU.cpp', '    mem.poke8 <Accessor::CPU> (addr, val);\n', '    // Vitrine: a cartridge may take it\n    if (mem.vitrineCartridge && mem.vitrineCartridge->write(mem.vitrineCartridge->context, addr, u16(val << 8 | val),\n                                                            !(addr & 1), addr & 1)) return;\n    mem.poke8 <Accessor::CPU> (addr, val);\n'), ('Components/CPU/CPU.cpp', '    mem.poke16 <Accessor::CPU> (addr, val);\n', '    // Vitrine: a cartridge may take it\n    if (mem.vitrineCartridge && mem.vitrineCartridge->write(mem.vitrineCartridge->context, addr, val, true, true)) return;\n    mem.poke16 <Accessor::CPU> (addr, val);\n'), ('Components/CPU/CPU.cpp', '    mem.poke32 <Accessor::CPU> (addr, val);\n', '    if (mem.vitrineCartridge) { write16(addr, u16(val >> 16)); write16(addr + 2, u16(val)); return; } // Vitrine\n    mem.poke32 <Accessor::CPU> (addr, val);\n'), ('Components/CPU/CPU.cpp', '    logmsg(LOG_INT, "Executing level %d IRQ\\n", level);\n', '    logmsg(LOG_INT, "Executing level %d IRQ\\n", level);\n    if (level == 7 && mem.vitrineCartridge) mem.vitrineCartridge->interrupt(mem.vitrineCartridge->context); // Vitrine\n'), ('Components/Paula/PaulaEvents.cpp', '    cpu.setIPL((iplPipe >> 24) & 0xFF);\n', "    cpu.setIPL(vitrineIpl()); // Vitrine: or a cartridge's level 7\n"), ('Components/Paula/Paula.cpp', '            cpu.setIPL(level);\n            break;\n', "            cpu.setIPL(mem.vitrineIpl(level)); // Vitrine: or a cartridge's level 7\n            break;\n"), ('Components/Paula/Paula.h', '    // Value pipe for emulating the delay on the IPL pins\n    u64 iplPipe;\n', "    // Value pipe for emulating the delay on the IPL pins\n    u64 iplPipe;\n\n    // Vitrine: the level on the CPU's interrupt lines: that pipe's end, or a cartridge's level 7 (see Memory.h)\n    u8 vitrineIpl() const { return mem.vitrineIpl(u8(iplPipe >> 24)); }\n")]

# A track of a PC's or an ST's format has only DOS sector marks, and the search for Amiga ones never ended.
DOS_TRACK_PATCHES = [
    ("rvlib/Images/Encoders/AmigaDecoder.cpp", '        if (mfm[1] == 0x89) continue;\n',
     '        if (mfm[1] == 0x89) {\n\n            // Vitrine: a track with no others ends the search, after two turns\n            if (it.offset() - offset < 2 * track.size()) continue;\n            if (result.empty()) throw DeviceError(DeviceError::SEEK_ERR);\n            break;\n        }\n'),
]

# A hard disk in memory keeps what its pages held before they were written, so that a state needs only the written ones.
HDF_STATE_PATCHES = [
    ('utlib/include/utl/storage/BackedBuffer.h', '#include <fstream>\n#include <vector>\n',
     '#include <fstream>\n#include <map>\n#include <vector>\n'),
    ('utlib/include/utl/storage/BackedBuffer.h', '    u64 vitrineWriteCount = 0;\n',
     '    u64 vitrineWriteCount = 0;\n\n    // Vitrine: what the pages held before they were first modified (see vitrineKeepOriginals)\n    bool vitrineKeeps = false;\n    std::map<isize, std::vector<u8>> vitrineOriginals;\n'),
    ('utlib/include/utl/storage/BackedBuffer.h', '    u64 vitrineWrites() const { return vitrineWriteCount; }\n',
     '    u64 vitrineWrites() const { return vitrineWriteCount; }\n\n    /* Vitrine: what the buffer holds now is the original. From here on, only what is written counts as modified, and\n     * vitrineRevert() takes it back. So a snapshot needs to hold no more of a disk in memory than what was written.\n     */\n    void vitrineKeepOriginals();\n    bool vitrineKeepsOriginals() const { return vitrineKeeps; }\n    void vitrineRevert();\n'),
    ('utlib/src/storage/BackedBuffer.cpp', '            if (pages[p] != Page::Dirty) { pages[p] = Page::Dirty; dirtyPages++; }\n        }\n    }\n    return MutableByteView(mem + offset, len);\n}\n',
     '            if (pages[p] != Page::Dirty) {\n\n                if (vitrineKeeps) { // Vitrine\n                    auto begin = mem + p * pageSize;\n                    vitrineOriginals.try_emplace(p, begin, begin + std::min(pageSize, bytes - p * pageSize));\n                }\n                pages[p] = Page::Dirty; dirtyPages++;\n            }\n        }\n    }\n    return MutableByteView(mem + offset, len);\n}\n\n// Vitrine\nvoid\nBackedBuffer::vitrineKeepOriginals()\n{\n    for (auto &page : pages) if (page == Page::Dirty) page = Page::Clean;\n    dirtyPages = 0;\n    vitrineOriginals.clear();\n    vitrineKeeps = true;\n}\n\n// Vitrine\nvoid\nBackedBuffer::vitrineRevert()\n{\n    for (const auto &[page, original] : vitrineOriginals) {\n        std::copy(original.begin(), original.end(), mem + page * pageSize);\n        pages[page] = Page::Clean;\n    }\n    dirtyPages = 0;\n    vitrineOriginals.clear();\n}\n'),
    ('rvlib/Images/BinaryImage.h', '    // Vitrine: never write the file back',
     '    // Vitrine: see utl::BackedBuffer::vitrineKeepOriginals\n    void vitrineKeepOriginals() { data.vitrineKeepOriginals(); }\n    bool vitrineKeepsOriginals() const { return data.vitrineKeepsOriginals(); }\n    void vitrineRevert() { data.vitrineRevert(); }\n\n    // Vitrine: never write the file back'),
    ('Peripherals/Drive/HardDrive.cpp', '#include <format>\n', '#include <algorithm>\n#include <cstring>\n#include <format>\n'),
    ('Peripherals/Drive/HardDrive.cpp', '    return image && config.snapshot && size()',
     "    // Vitrine: of a disk that keeps its originals, Vitrine's state holds what was written\n    if (image && image->vitrineKeepsOriginals()) return false;\n    return image && config.snapshot && size()"),
    ('Peripherals/Drive/HardDrive.cpp', '    worker << len;\n\n    image = nullptr;\n\n    if (len == diskIsOmitted) {\n',
     '    worker << len;\n\n    // Vitrine: the disk stays, as it was when it went in. What a snapshot from before 0.4.0 held is written to it\n    if (image && image->vitrineKeepsOriginals() && image->getSize() >= geometry.numBytes()) {\n\n        constexpr isize page = utl::BackedBuffer::pageSize;\n        image->vitrineRevert();\n        for (isize at = 0; at < len; at += page) {\n\n            auto count = std::min(page, isize(len) - at);\n            if (std::memcmp(image->byteView(at, count).data(), worker.ptr + at, size_t(count)) != 0)\n                std::memcpy(image->mutableByteView(at, count).data(), worker.ptr + at, size_t(count));\n        }\n        if (len > 0) worker.ptr += len;\n        if (len != diskIsPath) return;\n    }\n\n    image = nullptr;\n\n    if (len == diskIsOmitted) {\n'),
]

PATCHES = MIDI_PATCHES + DOS_TRACK_PATCHES + [
    # The Amiga without RetroShell, the remote servers and the GDB server.
    ("Components/Amiga.h", '#include "GdbServer.h"\n', ''),
    ("Components/Amiga.h", '#include "RemoteManager.h"\n#include "RetroShell.h"\n#include "RshServer.h"\n',
     '// Vitrine: RetroShell is not built; its Console.h used to bring these in for the rest of the core.\n'
     '#include "FileSystems/Amiga/FileSystem.h"\n#include "FileSystems/CBM/FileSystem.h"\n#include "ADFFile.h"\n'
     '#include "D64File.h"\n'
     'namespace vamiga {\nusing retro::vault::BlockNr;\nusing retro::vault::Volume;\nusing retro::vault::amiga::FileSystem;\n'
     'using retro::vault::amiga::FSName;\nusing retro::vault::amiga::FSBlock;\nusing retro::vault::ADFFile;\n'
     'using retro::vault::D64File;\n}\n'),
    ("Components/Amiga.h",
     "    RetroShell retroShell = RetroShell(*this, 0);\n    RetroShell rshShell = RetroShell(*this, 1);\n"
     "    RetroShell rpcShell = RetroShell(*this, 2);\n    RemoteManager remoteManager = RemoteManager(*this);\n",
     "    // Vitrine: RetroShell and the remote servers are not part of Vitrine's build.\n"),
    ("Components/Amiga.h", "        CLONE(remoteManager)\n        CLONE(retroShell)\n        CLONE(rshShell)\n        CLONE(rpcShell)\n", ""),
    ("Components/Amiga.cpp", "        &remoteManager,\n        &retroShell,\n        &rshShell,\n        &rpcShell,\n", ""),
    ("Components/Amiga.cpp", '    retroShell.asyncExec("commander");\n    retroShell.asyncExecScript(ss);\n',
     '    // Vitrine: workspaces are set up by RetroShell scripts, which Vitrine does not build.\n'
     '    throw std::runtime_error("Workspaces are not supported");\n'),
    ("Components/Amiga.cpp", "    remoteManager.gdbServer.breakpointReached();\n", ""),
    ("Components/Amiga.cpp",
     "                case Cmd::RSH_PRESS_KEY:\n\n                    retroShell.press(RSKey(cmd.value), cmd.value2);\n                    break;\n\n"
     "                case Cmd::RSH_PRESS_CHAR:\n\n                    retroShell.press(char(cmd.value));\n                    break;\n\n"
     "                case Cmd::RSH_PRESS_TEXT:\n\n                    retroShell.press(cmd.str);\n                    break;\n\n", ""),
    ("Components/Amiga.cpp",
     "                case Cmd::RSH_EXECUTE:\n\n                    retroShell.exec();\n                    rshShell.exec();\n"
     "                    rpcShell.exec();\n                    break;\n\n", ""),
    ("Components/Amiga.cpp",
     "    // Inform the GUI about new RetroShell content\n"
     "    if (retroShell.isDirty) { retroShell.isDirty = false; msgQueue.put(Msg::RSH_UPDATE, 0); }\n"
     "    if (rshShell.isDirty)   { rshShell.isDirty = false;   msgQueue.put(Msg::RSH_UPDATE, 1); }\n"
     "    if (rpcShell.isDirty)   { rpcShell.isDirty = false;   msgQueue.put(Msg::RSH_UPDATE, 2); }\n\n"
     "    // Update subcomponents\n    remoteManager.update();\n", ""),
    ("Components/Agnus/Agnus.cpp",
     "            if (isDue<SLOT_RSH0>(cycle)) {\n                retroShell.serviceEvent();\n            }\n"
     "            if (isDue<SLOT_RSH1>(cycle)) {\n                rshShell.serviceEvent();\n            }\n"
     "            if (isDue<SLOT_RSH2>(cycle)) {\n                rpcShell.serviceEvent();\n            }\n", ""),
    ("Components/Agnus/Agnus.cpp",
     "            if (isDue<SLOT_SER>(cycle)) {\n                remoteManager.serServer.serviceSerEvent();\n            }\n", ""),
    ("Components/Agnus/AgnusEvents.cpp",
     "    if (mask & 1LL << long(Class::RemoteManager)) {\n        remoteManager.info.record();\n    }\n"
     "    if (mask & 1LL << long(Class::RetroShell)) {\n        retroShell.info.record();\n        rshShell.info.record();\n"
     "        rpcShell.info.record();\n    }\n", ""),
    ("Components/Paula/UART/UART.cpp", '#include "RemoteManager.h"\n', ''),
    ("Components/Paula/UART/UART.cpp", "    } else {\n        remoteManager.serServer << char(transmitBuffer);\n    }\n",
     "    }  // Vitrine: no serial server\n"),
    ("Ports/SerialPort.cpp",
     "    if (config.device == SerialPortDevice::RETROSHELL) {\n\n        if (isprint(c) || c == '\\n') {\n            retroShell << c;\n        }\n    }\n",
     "    (void)c;  // Vitrine: RetroShell is not built\n"),
    ("Ports/SerialPort.cpp",
     "    if (config.device == SerialPortDevice::COMMANDER) {\n\n        switch (c) {\n\n            case '\\n':\n\n"
     "                retroShell.press(RSKey::RETURN);\n                break;\n\n            default:\n\n"
     "                if (isprint(c)) retroShell.press(c);\n                break;\n        }\n    }\n", ""),
    ("Infrastructure/SubComponent.h",
     "    class RemoteManager &remoteManager;\n    class RetroShell &retroShell;\n    class RetroShell &rshShell;\n"
     "    class RetroShell &rpcShell;\n", ""),
    ("Infrastructure/SubComponent.cpp",
     "remoteManager(ref.remoteManager),\nretroShell(ref.retroShell),\nrshShell(ref.rshShell),\nrpcShell(ref.rpcShell),\n", ""),
    ("Infrastructure/Defaults.cpp", '#include "Amiga.h"\n',
     '#include "Amiga.h"\n#include "RemoteManagerTypes.h"  // Vitrine: Amiga.h no longer brings it in\n'),
    ("Infrastructure/Emulator.h", "private:\n\n    // The main emulator instance\n    Amiga main = Amiga(*this, 0);\n",
     "public:  // Vitrine: Vitrine's core drives the main instance directly (src/cores/amiga/machine.cpp)\n\n"
     "    // The main emulator instance\n    Amiga main = Amiga(*this, 0);\n\nprivate:\n"),
    ("Infrastructure/Thread.h",
     "    bool isEmulatorThread() const { return std::this_thread::get_id() == thread.get_id(); }\n"
     "    bool isUserThread() const { return std::this_thread::get_id() != thread.get_id(); }\n",
     "    // Vitrine: with no emulator thread launched, the caller is both the emulator and the user thread.\n"
     "    bool isEmulatorThread() const { return !thread.joinable() || std::this_thread::get_id() == thread.get_id(); }\n"
     "    bool isUserThread() const { return !thread.joinable() || std::this_thread::get_id() != thread.get_id(); }\n"),
    # The machine runs in the caller's thread: Vitrine never launches vAmiga's emulator thread, and drives
    # Amiga::computeFrame itself, so state changes happen synchronously.
    ("Infrastructure/Thread.cpp",
     "    if (!isLaunched()) {\n\n        throw CoreError(CoreError::NOT_LAUNCHED,\n"
     "                        \"The emulator thread has not been launched yet. Missing call to launch().\");\n    }\n",
     "    // Vitrine: no emulator thread; state changes run in the caller's thread.\n"),
    # Lag detection: the machine counts the reads of its controls (the mouse and joystick counters, the pot and
    # button lines, CIA-A's fire buttons and the keyboard's serial register); a frame with none is a lag frame.
    ("Components/Amiga.h", "    // Host system information\n    Host host = Host(*this);\n",
     "    // Vitrine: the reads of the controls so far (lag detection, src/cores/amiga/machine.cpp); not state\n"
     "    i64 inputPolls = 0;\n\n"
     "    // Host system information\n    Host host = Host(*this);\n"),
    ("Components/Memory/Memory.cpp", "u16\nMemory::peekCustom16(u32 addr)\n{\n    u16 result;\n",
     "u16\nMemory::peekCustom16(u32 addr)\n{\n    u16 result;\n\n"
     "    // Vitrine: JOY0DAT, JOY1DAT, POT0DAT, POT1DAT and POTGOR are the controls (lag detection)\n"
     "    if (auto reg = addr & 0x1FE; reg == 0x00A || reg == 0x00C || reg == 0x012 || reg == 0x014 || reg == 0x016) {\n"
     "        amiga.inputPolls++;\n    }\n"),
    ("Components/CIA/CIARegs.cpp", '#include "Keyboard.h"\n', '#include "Keyboard.h"\n#include "Amiga.h"  // Vitrine\n'),
    ("Components/CIA/CIARegs.cpp", "    u8 result;\n\n    wakeUp();\n\n    switch(addr) {\n            \n        case 0x00: // CIA_DATA_PORT_A\n",
     "    u8 result;\n\n    wakeUp();\n\n"
     "    // Vitrine: CIA-A's port A (the fire buttons) and its serial register (the keyboard) are controls (lag detection)\n"
     "    if (isCIAA() && (addr == 0x00 || addr == 0x0C)) {\n        amiga.inputPolls++;\n    }\n\n"
     "    switch(addr) {\n            \n        case 0x00: // CIA_DATA_PORT_A\n"),
    # The audio pipeline's running state in the snapshot, so a restored state replays its sound exactly.
    ("Ports/AudioPort.h", AUDIO_STATE_OLD, AUDIO_STATE_NEW),
    # The real-time clock on emulated time from Vitrine's start setting, in UTC, never the host's clock or time zone.
    # An empty hard drive's description is the same before and after a snapshot is restored.
    ("Peripherals/Drive/HardDrive.cpp", 'HardDrive::_initialize()\n{\n\n}\n', 'HardDrive::_initialize()\n{\n    // Vitrine: an empty drive starts with the description a restored empty one gets (see _didLoad()), so the same\n    // machine gives the same snapshot before and after a restore\n    init();\n}\n'),
] + RTC_PATCHES + INPUT_PATCHES + FS_TIME_PATCHES + STEP_PATCHES + AKIKO_PATCHES + CD32PAD_PATCHES + PARALLEL_PATCHES + CDTV_PATCHES + SAMPLER_LOAD_PATCHES + CD32_OVERLAY_PATCHES + VARBEAM_PATCHES + SNAPSHOT_SPEED_PATCHES + HDF_STREAM_PATCHES + WRITE_COUNT_PATCHES + VIEWPORT_PATCHES + SCSI_PATCHES + RESET_PATCHES + STEP_HOOK_PATCHES + IRQ_STEP_PATCHES + A3000_PATCHES + CARTRIDGE_PATCHES + WORDSYNC_PATCHES + HDF_STATE_PATCHES  # the input devices' state in the snapshot


def main():
    # Build the vendored tree in memory, then write only what changed (an unchanged file keeps its timestamp, so
    # the build recompiles only what an edit touched) and delete what is no longer part of it.
    files = {}
    for f in sorted(SRC.rglob("*")):
        if f.is_dir():
            continue
        rel = f.relative_to(SRC)
        if (rel.parts[0] in DROPPED_DIRS and not KEEP_FROM_DROPPED(rel)) or f.name in DROPPED_FILES:
            continue
        data = f.read_bytes()
        if f.suffix in SOURCE_SUFFIXES:
            text = data.decode("utf-8").replace("\r\n", "\n")
            if "thirdparty" not in [p.lower() for p in rel.parts]:
                text = ("// SPDX-License-Identifier: MPL-2.0\n"
                        f"// Derived from: vAmiga Core/{rel.as_posix()} @ {COMMIT} (github.com/dirkwhoffmann/vAmiga)\n"
                        + text)
            files[rel.as_posix()] = text
        else:
            files[rel.as_posix()] = data
    for name, old, new in PATCHES:
        text = files[name]
        if text.count(old) != 1:
            sys.exit(f"patch does not apply once in {name}: {old[:60]!r}")
        files[name] = text.replace(old, new)
    files["vamiga.cmake"] = cmake_text(files)
    for name, content in files.items():
        path = DST / name
        data = content.encode("utf-8") if isinstance(content, str) else content
        if path.exists() and path.read_bytes() == data:
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    keep = {pathlib.PurePosixPath(n) for n in files} | {pathlib.PurePosixPath("README.md")}
    for path in sorted(DST.rglob("*"), reverse=True):
        rel = pathlib.PurePosixPath(path.relative_to(DST).as_posix())
        if path.is_file() and rel not in keep:
            path.unlink()
        elif path.is_dir() and not any(path.iterdir()):
            path.rmdir()


def cmake_text(files):
    sources = sorted(n for n in files if n.endswith((".cpp", ".c")))
    sources = [s for s in sources if s not in UNBUILT_SOURCES and not s.startswith(("RemoteServers/", "RetroShell/"))]
    dms = [s for s in sources if s.startswith("rvlib/ThirdParty/xdms/")]
    sources = [s for s in sources if s not in dms]
    includes = INCLUDE_DIRS
    lines = ["# SPDX-License-Identifier: GPL-3.0-or-later", "# Copyright (C) 2026 Vitrine contributors", "#",
             "# vAmiga's emulation (vendored, MPL-2.0: README.md here), built as vitrine_vamiga at the compiler's default",
             "# warning level: it keeps upstream's style; vitrine_target_defaults is for Vitrine's own code. Written by",
             "# tools/vamiga/vendor_vamiga.py; included from src/cores/CMakeLists.txt.", "",
             "set(VAMIGA_DIR ${CMAKE_CURRENT_LIST_DIR})",
             "# xDMS, a library of its own: the media library unpacks DMS disks with it too.", "add_library(xdms STATIC"]
    lines += [f"  ${{VAMIGA_DIR}}/{s}" for s in dms]
    lines += [")", "if(MSVC)", "  target_compile_options(xdms PRIVATE /w)",
              "  target_compile_definitions(xdms PRIVATE _CRT_SECURE_NO_WARNINGS)", "else()",
              "  target_compile_options(xdms PRIVATE -w)", "endif()", "add_library(vitrine_vamiga STATIC"]
    lines += [f"  ${{VAMIGA_DIR}}/{s}" for s in sources]
    lines += [")", "# SYSTEM: Vitrine code that includes these headers (machine.cpp) is not warned about vAmiga's own code.", "target_include_directories(vitrine_vamiga SYSTEM PUBLIC"]
    lines += ["  ${VAMIGA_DIR}" + ("" if i == "." else "/" + i) for i in includes]
    lines += [")",
              "target_link_libraries(vitrine_vamiga PRIVATE xdms)",
              "target_compile_features(vitrine_vamiga PUBLIC cxx_std_20)",
              "target_compile_definitions(vitrine_vamiga PUBLIC _USE_MATH_DEFINES)",
              "if(MSVC)",
              "  target_compile_options(vitrine_vamiga PRIVATE /utf-8 /bigobj /Zc:preprocessor /Zc:__cplusplus /W3 /wd4100",
              "                                               /wd4201 /wd4458 /wd4127 /wd4324 /wd4702 /wd4244 /wd4267)",
              "  target_compile_definitions(vitrine_vamiga PUBLIC NOMINMAX)",
              "else()",
              "  target_compile_options(vitrine_vamiga PRIVATE -Wno-unused-parameter -Wno-unused-but-set-variable",
              "                                               -Wno-missing-field-initializers -Wno-unused-function)",
              "endif()", ""]
    return "\n".join(lines)


main()
