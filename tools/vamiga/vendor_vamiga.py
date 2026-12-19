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
PATCHES = [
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
]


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
    includes = INCLUDE_DIRS
    lines = ["# SPDX-License-Identifier: GPL-3.0-or-later", "# Copyright (C) 2026 Vitrine contributors", "#",
             "# vAmiga's emulation (vendored, MPL-2.0: README.md here), built as vitrine_vamiga at the compiler's default",
             "# warning level: it keeps upstream's style; vitrine_target_defaults is for Vitrine's own code. Written by",
             "# tools/vamiga/vendor_vamiga.py; included from src/cores/CMakeLists.txt.", "",
             "set(VAMIGA_DIR ${CMAKE_CURRENT_LIST_DIR})", "add_library(vitrine_vamiga STATIC"]
    lines += [f"  ${{VAMIGA_DIR}}/{s}" for s in sources]
    lines += [")", "# SYSTEM: Vitrine code that includes these headers (machine.cpp) is not warned about vAmiga's own code.", "target_include_directories(vitrine_vamiga SYSTEM PUBLIC"]
    lines += ["  ${VAMIGA_DIR}" + ("" if i == "." else "/" + i) for i in includes]
    lines += [")",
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
