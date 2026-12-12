# Atari 8-bit firmware

Atari's own ROMs (the 400/800's OS-A and OS-B, the XL/XE OS revisions, the 1200XL's OS, Atari BASIC, the XEGS's
Missile Command) are copyright and are **not** shipped: the firmware manager finds them where the user puts them
(decision 19).

What ships is the fallback the core uses when no original is found: **AltirraOS** and **Altirra BASIC**, Avery
Lee's free replacements for the OS and BASIC, written from documented behaviour for compatibility rather than
copied from Atari's code. Like all firmware here, these files are data shipped alongside Vitrine, resolved by the
firmware manager and never compiled in. A packager who cannot ship them can leave this folder out.

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `altirraos-800.rom` | AltirraOS 3.44 for the 400/800 (`kernel.rom`) | 10240 | `1cbbdd12e5722bb802058c789fcd31ba61092d41` |
| `altirraos-xl.rom` | AltirraOS 3.44 for the XL/XE (`kernelxl.rom`) | 16384 | `bc5c2507c356b05b381ce49bcb42496c57858c1d` |
| `altirra-basic.rom` | Altirra 8K BASIC 1.59 (`atbasic.bin`) | 8192 | `95778af5688ec180baa9db364577d113bfc189ea` |
| `altirraos-5200.rom` | AltirraOS for the 5200 (`superkernel.rom`) | 2048 | `4d39662841c2045bd050c52bb44429b221ba9d6b` |

**Where from:** Altirra 4.40 (www.virtualdub.org/altirra.html, the x64 build's `KERNEL` resources 110, 174, 125 and
136, which `src/Altirra/res/*.rc` names as the build's `kernel.rom`, `kernelxl.rom`, `atbasic.bin` and
`superkernel.rom`). Their sources are in Altirra's source archive, `src/Kernel` and `src/ATBasic`.

**Licence:** the GNU all-permissive licence, as every source file of AltirraOS and Altirra BASIC states:

> Copyright (C) 2008-2016 Avery Lee (AltirraOS); Copyright (C) 2014-2016 Avery Lee (Altirra BASIC).
>
> Copying and distribution of this file, with or without modification, are permitted in any medium without royalty
> provided the copyright notice and this notice are preserved. This file is offered as-is, without any warranty.

**Compatibility:** AltirraOS aims at compatibility, not identity. Software that jumps into the middle of Atari's OS
(or checks its checksum) won't run on it, and accuracy work needs the originals. The core says which OS it runs.
