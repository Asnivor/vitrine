# Firmware

Every ROM and firmware file Vitrine can use, system by system, as each core declares it. **This page is
generated**: after changing a core's firmware, regenerate the tables with

```sh
vitrine-cli firmware --markdown > tables.md     # then paste them below this introduction
```

## What the columns mean

- **Firmware**: the id the core asks for.
- **Needed**: **required** means the machine won't start without it, for the model that uses it (a 128K ROM is
  required for the 128K, not for the 48K: the description says which model). **optional** means an add-on
  (a disk interface, a speech unit, an alternative ROM version) that is off or replaced without it.
- **Shipped**: **yes** means the file is redistributable and comes with Vitrine in `firmware/` (the ZX
  Spectrum's and Amstrad CPC's ROMs by Amstrad's permission, the SAM Coupé's, the free Altirra OS and BASIC
  for the Atari, the Open ROMs for the C64, C-BIOS for MSX). **no** means you supply it.
- **Known dumps**: the files Vitrine recognises, by size and SHA-1 (the file name is only a guide: Vitrine
  matches by content). **ideal** dumps are preferred to **acceptable** ones; **bad** dumps are known faulty and
  used only if nothing better is found. The CRC32 after the SHA-1 is there to search with, as lists of ROMs name files by it;
  Vitrine doesn't go by it. The MD5 and SHA-256 are on Vitrine's firmware page, on the website's machine pages and in
  `vitrine-cli firmware --checksums`. `python tools/firmware/checksums.py tests/data/local/firmware` works them all out from the
  files, after new dumps have gone into `site/catalogue.json`.

## Adding firmware

Drop ROM files (or a zip of them) onto the launcher: Vitrine hashes them, keeps the ones it recognises in
`userdata/firmware/`, and its firmware screen (Firmware... at the foot of the launcher) shows what each machine
needs and what it has found. `vitrine-cli firmware [--core <id>]` reports the same from the command line, and a
file can also be chosen by hand for any id.

## ZX Spectrum (`zxspectrum`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `zx.rom48` | ZX Spectrum 48K ROM | **required** | yes | `48K ROM`, 16384, `5ea7c2b824672e914525d1d5c419d71b84a426a2`, `ddee531f`, ideal |
| `zx.rom128` | ZX Spectrum 128 ROM | **required** | yes | `128 ROM`, 32768, `16375d42ea109b47edded7a16028de7fdb3013a1`, `2cbe8995`, ideal |
| `zx.romplus2` | ZX Spectrum +2 ROM | **required** | yes | `+2 ROM`, 32768, `8cafb292af58617907b9e6b9093d3588a75849b8`, `e7a517dc`, ideal |
| `zx.romplus2a` | ZX Spectrum +2A/+3 ROM | **required** | yes | `+2A/+3 ROM v4.1`, 65536, `929bf1a5e5687ebd8d7245f9b513a596c0ec21a4`, `96e3c17a`, ideal |
| `zx.rompentagon` | Pentagon 128 ROM (for the Pentagon model) | optional | no | `Pentagon 128 ROM`, 32768, `a584272f21dc82c14b7d4f1ed440e23a976e71f0`, `aa1ce4bd`, ideal |
| `zx.romtrdos` | TR-DOS ROM (for the Pentagon model and the Beta 128 interface) | optional | no | `TR-DOS ROM`, 16384, `282eb7bc819aad2a12fd954e76f7838a4e1a7929`, `d8882a8c`, ideal |
| `zx.romscorpion` | Scorpion ZS-256 ROM v2.94 (for the Scorpion model) | optional | no | `Scorpion ZS-256 ROM v2.94`, 65536, `083bb57ad52cc871b92d3e1794fd9790872c3584`, `99f57ce1`, ideal |
| `zx.romtc2048` | Timex Computer 2048 ROM (for the TC2048 model) | optional | no | `TC2048 ROM`, 16384, `febb2d495b6eda7cdcb4074935d6e9d9f328972d`, `f1b5fa67`, ideal |
| `zx.romts2068home` | Timex 2068 HOME ROM (for the TC2068 and TS2068 models) | optional | no | `TS2068 HOME ROM`, 16384, `1446cb2780a9dedf640404a639fa3ae518b2d8aa`, `bf44ec3f`, ideal<br>`Unipolbrit 2086 HOME ROM v1.2`, 16384, `1d525fe5cdc82ab46767f665ad735eb5363f1f51`, `5ddc0ca2`, acceptable |
| `zx.romts2068exrom` | Timex 2068 EXROM (for the TC2068 and TS2068 models) | optional | no | `TS2068 EXROM`, 8192, `7e265a2c1f621ed365ea23bdcafdedbc79c1299c`, `ae16233a`, ideal |
| `zx.romtk90x` | Microdigital TK90X ROM (for the TK90X model) | optional | no | `TK90X ROM`, 16384, `9a943a008be13194fb006bddffa7d22d2277813f`, `3e785f6f`, ideal |
| `zx.romtk95` | Microdigital TK95 ROM (for the TK95 model) | optional | no | `TK95 ROM`, 16384, `94edc401d43b0e9a9cdc1d35de4b6462dc414ab3`, `17368e07`, ideal |
| `zx.rominves` | Inves Spectrum+ ROM (for the Inves Spectrum+ model) | optional | no | `Inves Spectrum+ ROM`, 16384, `d020440638aff4d39467128413ef795677be9c23`, `8ff7a4d1`, ideal |
| `zx.romdidaktikgama` | Didaktik Gama ROM (for the Didaktik Gama model) | optional | no | `Didaktik Gama 1989 ROM`, 16384, `8466a9da0169666210ccff5d43376d70bae0ae9b`, `45c29401`, ideal<br>`Didaktik Gama 1988 ROM`, 16384, `09a91f85e82efa7f974d1b88c69636a02063d563`, `4ec7e078`, acceptable<br>`Didaktik Gama 1987 ROM`, 16384, `f62d1f3f35fda467cae468e890995614f6ec2357`, `43104909`, acceptable |
| `zx.romdidaktikm` | Didaktik M ROM (for the Didaktik M model) | optional | no | `Didaktik M 1992 ROM`, 16384, `23644fe949cbf527747959d07b72db01de378c4c`, `57264d4f`, ideal<br>`Didaktik M 1993 ROM`, 16384, `a3470d8d1a996ee2a1ffff8bd8044da6e907e07e`, `ec274b1b`, acceptable<br>`Didaktik M 1991 ROM`, 16384, `71d4d1a05fb936f616bcb05c3a276f79343ecd4d`, `beab69b8`, acceptable<br>`Didaktik M 1990 ROM`, 16384, `daee355a8ee58bc406873c1dd81eecb6161dd4bd`, `76f2db1e`, acceptable |
| `zx.romdidaktikkompakt` | Didaktik Kompakt ROM (for the Didaktik Kompakt model, with zx.d80) | optional | no | `Didaktik Kompakt ROM`, 16384, `cba35517d33a5c97e3d9110f12a417c6c5cdeca8`, `8ec8a625`, ideal |
| `zx.romelwro800` | Elwro 800 Junior ROM (for the Elwro 800 Junior model) | optional | no | `Elwro 800 Junior BASIC 04 and 14 with the boot ROM`, 24576, `959e6f479d3f8e733c89de0a1c4403acdcf88532`, `21a51386`, ideal |
| `zx.romhc85` | ICE Felix HC-85 ROM (for the HC-85 model) | optional | no | `HC-85 ROM`, 16384, `a4189db0bcdf8b39ed782b398828efb408fc4817`, `3ab60fb5`, ideal |
| `zx.romhc90` | ICE Felix HC-90 ROM (for the HC-90 model) | optional | no | `HC-90 ROM`, 16384, `25ef81905bed90497a749770170c24632efb2039`, `78c14d9a`, ideal |
| `zx.romhc91` | ICE Felix HC-91 ROM (for the HC-91 model) | optional | no | `HC-91 BASIC ROM, of a machine with CP/M`, 16384, `14a01d406e0124fae74cfe9267375c8217b7352f`, `167789fc`, ideal<br>`HC-91 ROM`, 16384, `967d5179ba2823e9c8dd9ddfb0430465aaddb554`, `8bf53761`, acceptable |
| `zx.romhc91cpm` | ICE Felix HC-91 CP/M ROM (for the HC-91 model's CP/M) | optional | no | `HC-91 CP/M ROM`, 16384, `89cc653840717091f8e769c3f2c5ca55e880b77e`, `18b8eb4d`, ideal |
| `zx.rombyte` | PEVM Byte ROM (for the Byte model) | optional | no | `PEVM Byte ROM, from Prusak (DD72 and DD73)`, 16384, `75757521340e212a40fc4b06eb0f24540dcd8ba9`, `903e0198`, ideal<br>`PEVM Byte ROM, first version`, 16384, `99f40727185abbb2413f218d69df021ae2e99e45`, `c13ba473`, acceptable |
| `zx.bytedd66` | PEVM Byte PROM DD66: where the ROM is corrected | optional | no | `PEVM Byte DD66`, 512, `3f5345763a30e5370199c454301de655e7f1a1da`, `f8f9766a`, ideal |
| `zx.bytedd71` | PEVM Byte PROM DD71: the corrections | optional | no | `PEVM Byte DD71`, 2048, `2365d45b028b1e91dffb5bcdc87bd26ca9a7c26f`, `c91b07c2`, ideal |
| `zx.romprofi` | Profi ROM (for the Profi model) | optional | no | `Profi ROM v1`, 65536, `2b33ab3561e7bc5997da7f0d3a2a906fe7ea960f`, `285a0985`, ideal<br>`Profi ROM v2`, 65536, `1b74a3251358c5f102bb87654f47b02281e15e9c`, `2ffd6cd9`, acceptable<br>`Profi ROM v4`, 65536, `b29c81a94658a4d50274ba953775a49e855534de`, `f07fbee8`, acceptable<br>`Profi ROM, JV Kramis V0.2`, 65536, `019bd00cc7939741d99b99beac6ae1298652e652`, `77327f52`, acceptable<br>`Profi ROM, Power Of Sound Group`, 65536, `907ac56219f325949a7c2fe8168799d9cdd5ba6c`, `a932676f`, acceptable |
| `zx.rompqdos` | PQ-DOS ROM (for the Profi's later board) | optional | no | `PQ-DOS 0.41h1`, 65536, `0e37b509642fedcbb01f76025ba23852ca15abb1`, `594e10fa`, ideal |
| `zx.romkay1024` | KAY-1024 ROM (for the KAY-1024 model) | optional | no | `KAY-1024 ROM, Kramis 0.3 (2000)`, 65536, `1d9c0606b380c000ca1dfa33f90a122ecf9df1f1`, `67351caa`, ideal<br>`KAY-1024 ROM, Kramis 0.2 (1998)`, 65536, `cfa9e6553aea72956fce4f0130c007981d684734`, `ab99c31e`, ideal<br>`KAY-1024 ROM, version 2.1, corrected`, 65536, `62dff832fe61943481a796e8029139d7d29819ea`, `7073faa8`, acceptable<br>`KAY-1024 ROM, version 2.1`, 65536, `8a0477dbee3599990e1dfb4f4d48035cc8f04756`, `878b4d9c`, acceptable<br>`KAY-1024 ROM, version 2.1p`, 65536, `6b1e120ad4dae84f0860a8c88c64e5a20b710279`, `3247bed6`, acceptable |
| `zx.romhc128` | ICE Felix HC-91+ BASIC ROM (for the HC-91+ model, with the 128's ROM) | optional | no | `HC-91+ BASIC ROM`, 16384, `cea0d14391b9e571460a816088a1c00ecb24afa3`, `0241e960`, ideal |
| `zx.cobraboot` | CoBra boot EPROM (for the CoBra model) | optional | no | `CoBra boot EPROM for disks, 80K`, 2048, `8776b6422e215f00f238c0e9eae29c553f57f280`, `44ab8fd9`, ideal<br>`CoBra boot EPROM, 80K, version 3`, 2048, `91af3f3fa50f2071f8ff081536bdf7e21e9823d9`, `8580494c`, acceptable<br>`CoBra boot EPROM, 80K, version 2`, 2048, `5b858b59e697d0368ea631ead14f5b2aa7954ccd`, `df6bd954`, acceptable<br>`CoBra boot EPROM, 80K, version 1`, 2048, `8aa1b3b056e311674a051ffc6a49af60cae409f3`, `f42d2342`, acceptable |
| `zx.romcobra` | CoBra BASIC with disk commands (for the CoBra model) | optional | no | `CoBra BASIC with disk commands (Devil)`, 16384, `de8f075f2f137b1f53c32e6d5cdce16f53ce2f88`, `d7f4b6b8`, ideal |
| `zx.cobraopus` | OPUS 3.2, monitor and assembler (for the CoBra model) | optional | no | `OPUS 3.2`, 16384, `89b9b7b408bcf53d02059dc958b9fea8d8c098ac`, `9d6dbb4c`, ideal |
| `zx.romhc2000` | ICE Felix HC-2000 BASIC ROM (for the HC-2000 model) | optional | no | `HC-2000 BASIC ROM, version 2`, 16384, `5e2096e6460ff2120c8ada97579fdf82c1199c09`, `65d90464`, ideal<br>`HC-2000 BASIC ROM, version 1`, 16384, `f8139fc38478691cf44944dc83fd6e70b0f002fb`, `453c1a5a`, acceptable |
| `zx.romhc2000cpm` | ICE Felix HC-2000 CP/M ROM (for the HC-2000 model) | optional | no | `HC-2000 CP/M ROM, version 2`, 8192, `f4712571f16ef6011e8bf46ad1cb8b0f26ed1b14`, `6e238767`, ideal<br>`HC-2000 CP/M ROM, version 2, misread`, 8192, `c2bcab2398fb493a31cf6c18ff1e4e9f55690d41`, bad<br>`HC-2000 CP/M ROM, version 1`, 16384, `55a30d99c37c86c55ce6c8ecbe593b81d9819e90`, `aaa373fe`, acceptable |
| `zx.hcif1` | ICE Felix disk interface ROM (for the HC computers) | optional | no | `Disk interface ROM, 640K disks (19 August 1992)`, 16384, `b76d2bebcd938238f790e395859d0d237637d33e`, `182d5c0c`, ideal<br>`Disk interface ROM, of an HC-91`, 16384, `8a3d3654ee98bcd12f9e27ddda7587e21290c794`, `9597df4c`, acceptable<br>`Disk interface ROM (22 November 1991)`, 16384, `e190001ae318982ed31f6c02b4201ca9126a739a`, `39967a21`, acceptable |
| `zx.romhobbit` | Hobbit ROM (for the Hobbit model) | optional | no | `Hobbit ROM with TR-DOS 5.03`, 65536, `dc5289d9467d87dd53b8c2017aa621b62ba33619`, `81b3fa54`, ideal<br>`Hobbit ROM with InterCompex's DOS (1991)`, 65536, `a7effcb1394e9190a68e2b6a649fda2ae3fadccf`, `89420d81`, acceptable<br>`Hobbit BASIC ROM, English`, 16384, `f5e06db506a77a0dabb25152b3016a6e43e8d149`, `c73780bd`, acceptable |
| `zx.romatm1` | ATM Turbo ROM (for the ATM Turbo model) | optional | no | `ATM Turbo ROM v1.03 (MAME)`, 65536, `a4adff05bb215dd126c47201b36956115b8fed76`, `4912e249`, ideal<br>`ATM Turbo ROM v1.03 with the resident`, 65536, `08190807c6b110cb2e657d8e7d0ad18668915375`, `cdec1dfb`, acceptable<br>`ATM Turbo ROM v1.03 (TOSEC)`, 65536, `315a020ec7e325ab780af57b86ac1ff3514810ac`, `71010ae9`, acceptable<br>`ATM Turbo ROM v1.04`, 65536, `67e6b771530df2f0f662b89a313ad0a8865fa892`, `e4c0671c`, acceptable |
| `zx.romatm2` | ATM Turbo 2 ROM (for the ATM Turbo 2 model) | optional | no | `ATM Turbo 2 ROM v1.06.12`, 65536, `2afc9994f026645c74b6c4b35bcee2e0bc0d6edc`, `75350b37`, ideal |
| `zx.romatm2plus` | ATM Turbo 2+ ROM (for the ATM Turbo 2+ model) | optional | no | `ATM Turbo 2+ ROM v1.07.13`, 65536, `8f0af0f3c0ff1644535f20545c73d01576d6e52f`, `34a91d53`, ideal<br>`ATM Turbo 2+ ROM v1.07.12`, 65536, `71ed9864e7aa85131de97cf1e53dc152e7c79488`, `05218c26`, acceptable<br>`ATM Turbo 2+ ROM v1.37`, 131072, `3fbb9ace7cb031e7365c19e4f8b67ed366e24064`, `e5ef44d9`, acceptable |
| `zx.atmfont` | ATM Turbo 2 character generator (for the ATM Turbo 2 and 2+ models) | optional | no | `ATM Turbo character generator`, 2048, `93b3774dc8a486643a1bdd48c606b0c84fa0e22b`, `1f4387d6`, ideal |
| `zx.plusd` | MGT +D ROM (for the +D disk interface) | optional | no | `+D ROM 1.A`, 8192, `6b841dc5797ef7eb219ad455cd1e434ca3b9d30d`, `569f7e55`, ideal |
| `zx.disciple` | MGT DISCiPLE ROM (for the DISCiPLE disk interface) | optional | no | `DISCiPLE ROM (GDOS)`, 8192, `9a75ed4b293f968985be4c9aa893cd88276d1ced`, `82047489`, ideal |
| `zx.plusd.unidos` | UNI-DOS ROM for the +D (for the +D with UNI-DOS) | optional | no | `+D UNI-DOS ROM`, 8192, `399c8c7c8335bc59849a2182c32347603fd0288a`, `60920496`, ideal |
| `zx.opus` | Opus Discovery ROM (for the Opus Discovery disk interface) | optional | no | `Opus Discovery ROM v2.2`, 8192, `0eee1c503f71709fce8b7560dadc2d07d15edb80`, `50f0eae0`, ideal<br>`Opus Discovery ROM v2.22`, 8192, `71f1c8a8b923f7751d1ff48d30b8e18a15b92591`, `08ce9949`, acceptable<br>`Opus Discovery ROM v2.1`, 8192, `31999a68901392bba907cf5a15e264b6759f1a29`, `619973f9`, acceptable<br>`QuickDOS v2.31 (MegaSoft)`, 8192, `2975f7eb61d44e898cdd6e3196893e95637f17ff`, `d042b32a`, acceptable<br>`EXCOM v2.28 (Paul Cheffings)`, 8192, `098a812c4707251f647553a2abc1436afa38f43c`, `29257418`, acceptable |
| `zx.d80` | Didaktik 80 ROM (MDOS 1; for the Didaktik 80 disk interface) | optional | no | `Didaktik 80 MDOS v1.0 (1992)`, 14336, `b2f780f8097743a5b418a531a4d2622406b03a5e`, `26e613d2`, ideal<br>`Didaktik 80 MDOS v1.0 (1991)`, 16384, `408db451040646b4f1db5108b47099a725b3d987`, `27547714`, acceptable |
| `zx.d80mdos2` | Didaktik 80 ROM (MDOS 2; for the Didaktik 80 with MDOS 2) | optional | no | `Didaktik 80 MDOS v2.0 (1993)`, 16384, `82670fda56708185cfa6c40ca44bbcf9f8e254a0`, `b5a18f73`, ideal<br>`Didaktik 80 MDOS 2.0 (MAME)`, 16384, `e8d3355051fb287dd0dda34ba8824442130c8254`, `9e79d022`, acceptable |
| `zx.disciple.unidos` | UNI-DOS ROM for the DISCiPLE (for the DISCiPLE with UNI-DOS) | optional | no | `DISCiPLE UNI-DOS ROM`, 8192, `6277abe6358c99ab894795536a1eb9393f25b9b1`, `1fe7f4fa`, ideal |
| `zx.if1` | ZX Interface 1 ROM, edition 2 (for the Interface 1) | optional | no | `Interface 1 ROM edition 2`, 8192, `5cfb6bca4177c45fefd571734576b55e3a127c08`, `bb66dd1e`, ideal |
| `zx.if1.ed1` | ZX Interface 1 ROM, edition 1 (for the Interface 1 with its first ROM) | optional | no | `Interface 1 ROM edition 1`, 8192, `4ffd9ed9c00cdc6f92ce69fdd8b618ef1203f48e`, `e72a12ae`, ideal |
| `zx.mf1` | Multiface One ROM (for the Multiface One) | optional | no | `Multiface One MU21 (ScNu E4)`, 8192, `ba28754a3cc31a4ca579829ed4310c313409cf5d`, `4b31a971`, ideal<br>`Multiface One MU21 (ScNu 67)`, 8192, `91a40d8f503ef825df3e2ed712897dbf4ca3671d`, `d720ec1b`, acceptable<br>`Multiface One MU20 (ScNu 23)`, 8192, `b442eb634a72fb63f1ccbbd0021a7a581152888d`, `d4ae8953`, acceptable<br>`Multiface One MU20 (ScNu FE)`, 8192, `20cd508b0143166558a7238c7a9ccfbe37b90b0d`, `fa1b8b0d`, acceptable<br>`Multiface One MU12 (ScNu CB)`, 8192, `c3018d1b495b8bc0a135038db0987de7091c9d4c`, `c88fbf9f`, acceptable |
| `zx.mf128` | Multiface 128 ROM (for the Multiface 128) | optional | no | `Multiface 128 87.2 v36`, 8192, `8df204ab490b87c389971ce0c7fb5f9cbd281f14`, `78ec8cfd`, ideal<br>`Multiface 128 87.12 v35`, 8192, `6cd6fd2c0fbb40a989a568db9d08ba8eed49cbbd`, `cfefd560`, acceptable<br>`Multiface 128 87.1 v34`, 8192, `2104962bb6097e58fcab63969bbaca424a872bb5`, `8d8cfd39`, acceptable<br>`Multiface 128 87.2 (ScNu 1D)`, 8192, `f03f4ecbcf4a654f4775d16bda0d4cc47f884379`, `f473991e`, acceptable |
| `zx.mf3` | Multiface 3 ROM (for the Multiface 3) | optional | no | `Multiface 3 3C v50`, 8192, `5d74d2e2e5a537639da92ff120f8a6d86f474495`, `2d594640`, ideal |
| `zx.currah` | Currah MicroSpeech ROM (for the Currah MicroSpeech) | optional | no | `MicroSpeech (Currah)`, 2048, `90dbba5afbf07949df9cbdcb0a8ec0b106340422`, `ce7cf52e`, ideal |
| `zx.sp0256al2` | SP0256-AL2 speech ROM (for the Currah MicroSpeech) | optional | no | `SP0256-AL2`, 2048, `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc`, `b504ac15`, ideal |

## SAM Coupé (`samcoupe`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sam.rom` | SAM Coupé ROM (32K) | **required** | yes | `ROM v3.1`, 32768, `c86601633fb61a8c517f7657aad9af4e6870f2ee`, `0b7e3585`, ideal<br>`ROM v3.0`, 32768, `d390f0be420dfb12b1e54a4f528b5055d7d97e2a`, `e535c25d`, ideal |
| `sam.sp0256al2` | SP0256-AL2 speech ROM (for the VoiceBox) | optional | no | `SP0256-AL2`, 2048, `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc`, `b504ac15`, ideal |
| `sam.atomlite` | Atom Lite boot ROM (32K, for the Atom Lite hard disk) | optional | no | `Atom Lite boot ROM v2.2`, 32768, `b2303b7200f5a17b54b841af9f0604db7bbdd1ab`, `9cf316a8`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## Amstrad CPC (`amstradcpc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cpc.os464` | CPC 464 OS ROM | **required** | yes | `OS 464`, 16384, `475c8080065a7aa9984daca0415a3d70a5305be2`, `815752df`, ideal |
| `cpc.os464_es` | Spanish CPC 464 OS ROM (also the CPC 472's) | optional | no | `OS 464, Spanish`, 16384, `6a0ca5ba328976d7e855a39ffb2aab293f1101dd`, `09f2ab2b`, ideal |
| `cpc.basic10` | Locomotive BASIC 1.0 ROM | **required** | yes | `BASIC 1.0`, 16384, `0e414c79f7d4458c68ddc0fc2fec96b0045fda88`, `7d9a3bac`, ideal |
| `cpc.os664` | CPC 664 OS ROM | **required** | yes | `OS 664`, 16384, `285cfd583b69b4a50cd1bf2d0ce2a2eb2e5863ec`, `3f5a6dc4`, ideal |
| `cpc.basic664` | CPC 664 BASIC ROM | **required** | yes | `BASIC 1.1 (664)`, 16384, `471b8068f29e6e9c43723864e220c0b0387f5cbe`, `32fee492`, ideal |
| `cpc.os6128` | CPC 6128 OS ROM | **required** | yes | `OS 6128`, 16384, `732ac62865052d7526a0a1a93f5beb66fa18f67d`, `0219bb74`, ideal |
| `cpc.basic11` | Locomotive BASIC 1.1 ROM | **required** | yes | `BASIC 1.1`, 16384, `d7d03755099d0aff501fa5fffc9c0b14c0825448`, `ca6af63d`, ideal |
| `cpc.amsdos` | AMSDOS ROM | **required** | yes | `AMSDOS 0.5`, 16384, `39102c8e9cb55fcc0b9b62098780ed4a3cb6a4bb`, `1fe22ecd`, ideal |
| `cpc.kccompact_os` | KC compact operating system ROM | optional | no | `KC compact OS`, 16384, `f828045e98e767f737fd93df0af03917f936ad08`, `7f9ab3f7`, ideal |
| `cpc.kccompact_colour` | KC compact colour ROM (farben) | optional | no | `KC compact colours`, 2048, `2f229ac9f62d56973139dad9992c208421bc0f51`, `a50fa3cf`, ideal |
| `cpc.aleste` | Aleste 520EX ROM (OS, BASIC, AMSDOS and the MSX-DOS loader) | optional | no | `Aleste 520EX`, 65536, `ad5827582cb19eaaae1b76e67df62d96da6ad96b`, `e8c2a9a1`, ideal |
| `cpc.aleste_colour` | Aleste 520EX colour PROM (RFCOLDAT) | optional | no | `RFCOLDAT`, 2048, `2f4c51fcfaacb8deed68f6ae9388b870bc962cef`, `c6ace0e6`, ideal |
| `cpc.m4rom` | M4 Board ROM | optional | no | `M4ROM 2.0.6`, 16384, `05f9447d307ab17eae9e2100f91c36b0c9560d4b`, `2a214caf`, ideal |
| `cpc.sp0256al2` | SP0256-AL2 speech ROM | optional | no | `SP0256-AL2`, 2048, `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc`, `b504ac15`, ideal |

## BBC Micro (`bbcmicro`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `bbc.os12` | OS 1.20 (Model A and B) | **required** | no | `OS 1.20`, 16384, `0d9bcaf6a393c9ce2359ed700ddb53c232c2c45d`, `3c14fc70`, ideal |
| `bbc.basic2` | BASIC II | **required** | no | `BASIC II`, 16384, `4a7393f3a45ea309f744441c16723e2ef447a281`, `79434781`, ideal |
| `bbc.bplusmos` | B+ MOS | optional | no | `B+ MOS 2.00`, 16384, `1a663b9d1022aeea65f07d3d1d6e0a4ad81c0330`, `66c8d893`, ideal |
| `bbc.dfs090` | Acorn DFS 0.90 (the 8271) | optional | no | `DFS 0.90`, 8192, `5cc0f14b8f46855c70eaa653cca4ad079b458732`, `3ce609cf`, ideal |
| `bbc.phrom_a` | Acorn speech system PHROM A (TMS6100, CM62024) | optional | no | `PHROM A`, 16384, `b369809275cb67dfd8a749265e91adb2d2558ae6`, `98e1bf9e`, ideal |
| `bbc.tube110` | 6502 Second Processor client ROM (Tube 1.10) | optional | no | `Tube 1.10`, 2048, `5f461811edd22c08d5fb0e13a7bae99ee571c9f6`, `9ec2dbd0`, ideal |
| `bbc.torch_cccp102` | Torch Z80 Communicator ROM (CCCP 1.02) | optional | no | `CCCP 1.02`, 8192, `e6ee738e5f2f8556002b79d18caa8ef21f14e08d`, `2eb40a21`, ideal |
| `bbc.torch_mcp120cbl` | Torch MCP 1.20 (Model B with the 8271) | optional | no | `MCP 1.20 CBL`, 16384, `2e54ef15692ba7dd9fcfd1ef0d660464a772b156`, `851d0879`, ideal |
| `bbc.torch_mcp121abw` | Torch MCP 1.21 (Model B and B+ with the 1770) | optional | no | `MCP 1.21 ABW`, 16384, `27172e29f1020147c7ae52111b4234ee4a22e627`, `5e4a4a56`, ideal |
| `bbc.torch_mcp122abm` | Torch MCP 1.22 (Master 128) | optional | no | `MCP 1.22 ABM`, 16384, `35843ace281494ab40463a69a263244d0cb0ecd6`, `596be795`, ideal |
| `bbc.dfs226` | Acorn 1770 DFS 2.26 | **required** | no | `DFS 2.26`, 16384, `cf2ebc422a8d24ec6f1a0320520c38a0e704109a`, `5ae33e94`, ideal |
| `bbc.opus_ddos345` | Opus DDOS 3.45 | optional | no | `DDOS 3.45`, 16384, `1c5a68e08abbb7ffe663151c59088f750d2287a9`, `c0163b95`, ideal |
| `bbc.watford_ddfs153` | Watford DDFS 1.53 | optional | no | `DDFS 1.53`, 16384, `6719dc958f2631e6dc8f045429797b289bfe649a`, `e1be4ee4`, ideal |
| `bbc.m128_320_mos` | Master 128 MOS 3.20 | optional | no | `MOS 3.20`, 16384, `04d5876999f93fc61a18f172b1fbb3b75db733ac`, `aa317ef5`, ideal |
| `bbc.m128_320_terminal` | Master 128 MOS 3.20 Terminal | optional | no | `Terminal`, 16384, `d990f41a3a0605127083a3cf7a3a676dd30423ef`, `353b46b0`, ideal |
| `bbc.m128_320_view` | Master 128 MOS 3.20 VIEW | optional | no | `VIEW`, 16384, `14820174e8ea802f1ae95186285a4592fd519699`, `bdc9b5df`, ideal |
| `bbc.m128_320_adfs` | Master 128 MOS 3.20 ADFS | optional | no | `ADFS`, 16384, `7557e99be10d81c0395df2dc6c2f8e2f95896c29`, `10583dfe`, ideal |
| `bbc.m128_320_basic4` | Master 128 MOS 3.20 BASIC IV | optional | no | `BASIC IV`, 16384, `c45fd3c0abdcd32b78d2288addd2a777b19e9a1d`, `805529c7`, ideal |
| `bbc.m128_320_edit` | Master 128 MOS 3.20 EDIT | optional | no | `EDIT`, 16384, `96d209441f4cabacf3d4e8e9da68cce918ea923e`, `1a4a1113`, ideal |
| `bbc.m128_320_viewsheet` | Master 128 MOS 3.20 ViewSheet | optional | no | `ViewSheet`, 16384, `b7e85a55f517959912422b02248a03a4d32f6998`, `1a831564`, ideal |
| `bbc.m128_320_dfs` | Master 128 MOS 3.20 DFS | optional | no | `DFS`, 16384, `cff80460954b3b9f75c83bd6a301c45d24d118a6`, `5e5d82ca`, ideal |
| `bbc.m128_350_mos` | Master 128 MOS 3.50 | optional | no | `MOS 3.50`, 16384, `3b6f5a82a4581da9a0a4ccd203571141720ddbd2`, `f8b84874`, ideal |
| `bbc.m128_350_terminal` | Master 128 MOS 3.50 Terminal | optional | no | `Terminal`, 16384, `4ca97b439e8bcecb56531dc3864c1e5778099762`, `9f375368`, ideal |
| `bbc.m128_350_view` | Master 128 MOS 3.50 VIEW | optional | no | `VIEW`, 16384, `313a248dadcd9e0a3a25032c3d2cf388bee7432c`, `55846c15`, ideal |
| `bbc.m128_350_adfs` | Master 128 MOS 3.50 ADFS | optional | no | `ADFS`, 16384, `c81cf13f11d9783efbebebc63f5525f4373f7cd7`, `55c22377`, ideal |
| `bbc.m128_350_basic4` | Master 128 MOS 3.50 BASIC IV | optional | no | `BASIC IV`, 16384, `8e9d3eeba3797d966505a538252c73222cb5d202`, `6c6f5cd8`, ideal |
| `bbc.m128_350_edit` | Master 128 MOS 3.50 EDIT | optional | no | `EDIT`, 16384, `85519afe983a5a4cee33d4c061bc4a0c77eef922`, `5ba2edce`, ideal |
| `bbc.m128_350_viewsheet` | Master 128 MOS 3.50 ViewSheet | optional | no | `ViewSheet`, 16384, `7e97cd3539ab973f898bae17714285a6e85042ea`, `976f7beb`, ideal |
| `bbc.m128_350_dfs` | Master 128 MOS 3.50 DFS | optional | no | `DFS`, 16384, `0a1cc8747e49390ae0d80458649ab1df0fbd8372`, `3537cd95`, ideal |
| `bbc.compact_mos` | Master Compact MOS 5.10 | optional | no | `MOS 5.10`, 16384, `844b056bcfb4a585fc5fd0f0bdfd8a849e686ce2`, `56c83755`, ideal |
| `bbc.compact_utils` | Master Compact utilities | optional | no | `Utilities`, 16384, `8134476d88509b024fbc81cba1b4e89cb8e3d655`, `9a742d06`, ideal |
| `bbc.compact_basic4` | Master Compact BASIC IV | optional | no | `BASIC IV`, 16384, `2278018884c65ef7b4edd174505ac1138e4dc2db`, `c0ddabc4`, ideal |
| `bbc.compact_adfs` | Master Compact ADFS | optional | no | `ADFS`, 16384, `a080fff109e19d189c324eb8537e1764b6fb0a01`, `45408fbb`, ideal |
| `bbc.pc128s` | Olivetti PC 128 S ROM (MOS I5.10C, ADFS, BASIC, utilities) | optional | no | `MOS I5.10C`, 65536, `ad231ed21a55e493b553703285530d1cacd3de7a`, `c16858d3`, ideal |

## Commodore 64 (`c64`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `c64.kernal` | KERNAL | optional | no | `KERNAL 901227-03`, 8192, `1d503e56df85a62fee696e7618dc5b4e781df1bb`, `dbe3e7c7`, ideal<br>`KERNAL 901227-02`, 8192, `0e2e4ee3f2d41f00bed72f9ab588b83e306fdb13`, `a5c687b3`, acceptable<br>`KERNAL 901227-01`, 8192, `87cc04d61fc748b82df09856847bb5c2754a2033`, `dce782fa`, acceptable |
| `c64.kernal.gs` | C64GS KERNAL | optional | no | `KERNAL 390852-01 (C64GS)`, 8192, `3ad6cc1837c679a11f551ad1cf1a32dd84ace719`, `505365d4`, ideal |
| `c64.kernal.sx` | SX-64 KERNAL | optional | no | `KERNAL 251104-04 (SX-64)`, 8192, `aa136e91ecf3c5ac64f696b3dbcbfc5ba0871c98`, `2c5965d4`, ideal |
| `c64.basic` | BASIC V2 | optional | no | `BASIC 901226-01`, 8192, `79015323128650c742a3694c9429aa91f355905e`, `f833d117`, ideal |
| `c64.chargen` | Character ROM | optional | yes | `Character ROM 901225-01`, 4096, `adc7c31e18c7c7413d54802ef2f4193da14711aa`, `ec4272ee`, ideal<br>`MEGA65 Open ROMs character set`, 4096, `466e399a5e994b52f6cef6019b32b9f6b504cd14`, `dcf078e5`, acceptable |
| `c64.openroms_kernal` | MEGA65 Open ROMs KERNAL | **required** | yes | `Open ROMs KERNAL (generic)`, 8192, `2ecf1bf1553bf77ba8a007a18a1a7c291d215b33`, `bfbf388e`, acceptable |
| `c64.openroms_basic` | MEGA65 Open ROMs BASIC | **required** | yes | `Open ROMs BASIC (generic)`, 8192, `4468852d4fde3394ca750f45d1c83914e218dac5`, `e2c7a8b3`, acceptable |
| `c64.1571` | 1571 DOS ROM | optional | no | `1571 DOS 310654-05`, 32768, `f1be619c106641a685f6609e4d43d6fc9eac1e70`, `5755bae3`, ideal |
| `c64.1581` | 1581 DOS ROM | optional | no | `1581 DOS 318045-02`, 32768, `01228eae6f066bd9b7b2b6a7fa3f667e41dad393`, `a9011b84`, ideal |
| `c64.1541ii` | 1541-II DOS ROM | optional | no | `1541-II DOS 251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `c64.1541.c000` | 1541 DOS ROM ($C000) | optional | no | `1541 DOS 325302-01`, 8192, `8e0547430135ba462525c224e76356bd3d430f11`, `29ae9752`, ideal |
| `c64.1541.e000` | 1541 DOS ROM ($E000) | optional | no | `1541 DOS 901229-05`, 8192, `f5d60777440829e46dc91285e662ba072acd2d8b`, `361c9f37`, ideal<br>`1541 DOS 901229-03`, 8192, `03d17bd745066f1ead801c5183ac1d3af7809744`, `9126e74a`, acceptable |

## Atari 8-bit (`atari800`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atari800.os_a_ntsc` | 400/800 OS-A (NTSC) | optional | no | `OS-A NTSC (CO12399B, CO12499A, CO14599A)`, 10240, `f821911f16ed613d72d4b255b3e68ab2d07041ac`, `c1b3bb02`, ideal |
| `atari800.os_a_pal` | 400/800 OS-A (PAL) | optional | no | `OS-A PAL (CO12399B, CO15199, CO15299)`, 10240, `6dd53356159a129ed12367beb3b24a771d41adb0`, `72b3fed4`, ideal |
| `atari800.os_b_ntsc` | 400/800 OS-B (NTSC) | optional | no | `OS-B NTSC (CO12399B, CO12499B, CO14599B)`, 10240, `db1031585968cfc6ec2ecda5c9a5a52f61444a3b`, `0e86d61d`, ideal<br>`OS-B NTSC (XFormer patched)`, 10240, `f1f0741b1d34fb4350cf7cb8ab3b6ea11cdd8174`, `3e28a1fe`, acceptable |
| `atari800.os_xl_r1` | XL/XE OS revision 1 (600XL) | optional | no | `XL OS rev. 1 (CO62024)`, 16384, `881d030656b40bbe48f15a696b28f22c0b752ab0`, `643bcc98`, ideal |
| `atari800.os_xl_r2` | XL/XE OS revision 2 (800XL) | optional | no | `XL OS rev. 2 (CO61598B)`, 16384, `ae4f523ba08b6fd59f3cae515a2b2410bbd98f55`, `1f9cd270`, ideal |
| `atari800.os_xl_r3` | XL/XE OS revision 3 (XE) | optional | no | `XL/XE OS rev. 3 (C300717)`, 16384, `f03b9b93000ee84abb9cf8d6367241006f172182`, `29f133f7`, ideal<br>`XL/XE OS rev. 3B (Arabic 65XE, C101700)`, 16384, `a36b8b20f657580f172749bb0625c08706ed824c`, `45f47988`, acceptable |
| `atari800.os_xl_r4` | XL/XE OS revision 4 (XEGS) | optional | no | `XL/XE/XEGS OS rev. 4`, 16384, `decde89fbae90adb591ad2fc553d35f49030c129`, `1eaf4002`, ideal |
| `atari800.os_1200xl_r10` | 1200XL OS revision 10 | optional | no | `1200XL OS rev. 10 (CO60616A, CO60617A)`, 16384, `83c9afee8828a4026c55f10f920c42f76ad9ff65`, `c5c11546`, ideal |
| `atari800.os_1200xl_r11` | 1200XL OS revision 11 | optional | no | `1200XL OS rev. 11 (CO60616B, CO60617B)`, 16384, `5833e3a51d3a966a42baea37c40c01186e8a89cc`, `1a1d7b1b`, ideal |
| `atari800.basic_a` | Atari BASIC revision A | optional | no | `Atari BASIC rev. A`, 8192, `70cdf57469a208528f78a14275837352e90e20f1`, `4bec4de2`, ideal |
| `atari800.basic_b` | Atari BASIC revision B | optional | no | `Atari BASIC rev. B (CO60302A)`, 8192, `7ad88dd99ff4a6ee66f6d162074db6f8bef7a9b6`, `f0202fb3`, ideal |
| `atari800.basic_c` | Atari BASIC revision C | optional | no | `Atari BASIC rev. C (CO24947A)`, 8192, `3693c9cb9bf3b41bae1150f7a8264992468fc8c0`, `7d684184`, ideal |
| `atari800.xegs_game` | XEGS Missile Command | optional | no | `XEGS built-in Missile Command`, 8192, `a107db7f16a1129cf9d933c9cf4f013b068c9e82`, `bdca01fb`, ideal |
| `atari800.altirra_os_800` | AltirraOS (400/800) | **required** | yes | `AltirraOS 3.44 for the 400/800`, 10240, `1cbbdd12e5722bb802058c789fcd31ba61092d41`, `306064d2`, acceptable |
| `atari800.altirra_os_xl` | AltirraOS (XL/XE) | **required** | yes | `AltirraOS 3.44 for the XL/XE`, 16384, `bc5c2507c356b05b381ce49bcb42496c57858c1d`, `2eee705f`, acceptable |
| `atari800.altirra_basic` | Altirra BASIC | **required** | yes | `Altirra BASIC 1.59`, 8192, `95778af5688ec180baa9db364577d113bfc189ea`, `3a961990`, acceptable |

## Memotech MTX (`mtx`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mtx.os` | MTX OS ROM (8K) | **required** | no | `OS ROM (mtx1a.9h, UK)`, 8192, `3804503a58f0bcdea96bb6488833782ebd03976d`, `9ca858cc`, ideal<br>`OS ROM MTX2A (German MTX500, primrosebank)`, 8192, `8c950051b830e5e0c41072d6bd893151acd3839d`, `1c7bbe98`, acceptable |
| `mtx.basic` | MTX BASIC ROM (8K, ROM 0) | **required** | no | `BASIC ROM (mtx1b.8h, UK)`, 8192, `c49782a82a7f068c1195cd967882ba9edd546eaf`, `87b4e59c`, ideal<br>`BASIC ROM MTX2B (German MTX500, primrosebank)`, 8192, `3ec1f7f476a21ca3206012ded22198c020b47f7d`, `599d5b6b`, acceptable |
| `mtx.assem` | MTX assembler ROM (8K, ROM 1) | **required** | no | `ASSEM ROM (mtx1c.10h)`, 8192, `d1882c4ea61a68b1715bd634ded5603e18a99c5f`, `9d7538c3`, ideal |
| `mtx.sdx` | SDX ROM (8K, ROM 5: the SDX's BASIC extension, for the disk systems) | optional | no | `SDX type 07 (MEMU's)`, 8192, `96482bf5ef318d45aa7d329c6cfb27306c817f94`, `af8fad6a`, ideal<br>`SDX BASIC type 07 (sdxbas07, MAME's)`, 8192, `05c89db8e39ec3165b4620432f48e1d59abe10dd`, `db88b245`, acceptable<br>`SDX BASIC type 03 (sdxbas03, MAME's)`, 8192, `f08e6a8cffbb3ca39633be6e9958bec85d1e5981`, `2fc46a46`, acceptable<br>`SDX BASIC type 07, Memotech's own (checksum 1F97, primrosebank; MEMU's has Andy Key's fixes)`, 8192, `ac51a59bd7cd33b87bfd75c47f0aba3044d024ab`, `a5b4f052`, acceptable |
| `mtx.cpm` | CP/M boot ROM (8K, ROM 4: boots CP/M from the SDX) | optional | no | `CP/M boot type 07 (MEMU's)`, 8192, `1f2b9aa2178c937a357fc28b31a617ad47c8fee0`, `e2b25158`, ideal<br>`SDX CP/M type 07 (sdxcpm07, MAME's)`, 8192, `c633ce1054b45afda53116e0c6e272a1ae6a2155`, `622a04ea`, acceptable |
| `mtx.fdx` | FDX boot PROM (8K, ROM 4: the FDX's bootstrap, its FDCX1 disc handler and CP/M boot) | optional | no | `FDX01-V03, 6/4/84 (checksum C91E, primrosebank)`, 8192, `0e83561dec5cdd6ca51d6b0854e29b4adeb545d8`, `602c5873`, ideal<br>`FDX02-V03 (checksum E435, primrosebank)`, 8192, `4671ee49bb96262b0468f7122a49bf2588170903`, `ed98d6dd`, acceptable |
| `mtx.fdxbas` | FDX BASIC ROM (16K, two 8K builds; the first in ROM 5: the single-drive FDX's USER commands, type 03) | optional | no | `Single-disk FDX (checksum 7E63, primrosebank)`, 16384, `e631ae09828ee61a46698548dee109bf8be06029`, `a140502c`, ideal |
| `mtx.cfx` | CFX ROM (up to 16K, ROM slots 4 and 5: for the CFX) | optional | no | `CFX (MEMU's)`, 15381, `704c67929ba44e878662db51cd34d49dd5c1d3be`, `8e98573a`, ideal<br>`CFX Duo 15 build 153 (MAME's)`, 15100, `3973016bbbd36ac958915e187f26816ec431ef87`, `77b31543`, ideal<br>`CFX Duo 15 build 151 (MAME's)`, 15100, `33a7f503a84602aaf93ba61f55a3e4d5dbb223ce`, `4c7366c7`, acceptable<br>`CFX Duo 12 build 103 (MAME's)`, 16384, `3e8dcc3d88158e0dc30d7d9ecec7e427883f7171`, `4fbe5ab7`, acceptable |
| `mtx.80col` | 80-column board character PROMs (8K, graphics then alpha; or the 4K alpha alone; without them, MEMU's drawing of the characters) | optional | no | `the graphics and alpha PROMs together (80char_0743, checksum 0743, primrosebank)`, 8192, `ff94cd006de82ec501647eb0bcc2fe36ec1b03bb`, `80c0495e`, ideal<br>`80z_7a.bin (alpha, MAME's)`, 4096, `f84883f79bed34501e5828336894fad929bddbb5`, `ea6fe865`, ideal |

## Tatung Einstein (`einstein`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `einstein.mos12` | MOS 1.2 (the i023 ROM, 8K) | optional | no | `MOS 1.2 (mos12.i023)`, 8192, `a02125d8ebcda48aa784adbb42a8b2d7ef3a4b77`, `ec134953`, ideal |
| `einstein.mos121` | MOS 1.21 (the i023 ROM, 8K) | optional | no | `MOS 1.21 (mos121.i023)`, 8192, `f75aaaa777d0fd92225acba291f6bf428b341d3e`, `a746eeb6`, ideal |
| `einstein.mos21` | Einstein 256 MOS 2.1 (the i008 ROM, 16K) | optional | no | `MOS 2.1 (mos21.i008)`, 16384, `9168df70af6746c88748049d1b9d119a29e605de`, `d1bb5efc`, ideal |

## Oric (`oric`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `oric.basic11` | Atmos BASIC 1.1 | **required** | no | `BASIC 1.1b`, 16384, `9451a1a09d8f75944dbd6f91193fc360f1de80ac`, `c3a92bef`, ideal<br>`BASIC 1.1 UK`, 16384, `589ff66fac8e06d65af3369491faa67a71f1322a`, `303370d1`, acceptable |
| `oric.basic10` | Oric-1 BASIC 1.0 | optional | no | `BASIC 1.0`, 16384, `333116e6884d85aaa4dfc7578a91cceeea66d016`, `f18710b4`, ideal<br>`BASIC 1.0 UK`, 16384, `84759cc8faae53070f1c8ce8408982a0edcb0796`, `d6006a01`, acceptable |
| `oric.microdisc` | Microdisc EPROM | optional | no | `Microdisc`, 8192, `0d2ef6e67322f48f4b7e08d8bbe68827e2074561`, `a9664a9c`, ideal |
| `oric.jasmin` | Jasmin ROM | optional | no | `Jasmin`, 2048, `70e59b8abd67092f050462abc6cb5271e4c15f01`, `37220e89`, ideal |
| `oric.pravetz8d` | Pravetz 8D ROM | optional | no | `Pravetz 8D`, 16384, `7afc276cb118adff72e4f16698f94bf3b2c64146`, `58079502`, ideal |
| `oric.telemon` | Telestrat Telemon 2.4 | optional | no | `Telemon 2.4`, 16384, `86fc8dc0932f983efa199e31ae05a4424772f959`, `aa727c5d`, ideal |
| `oric.hyperbasic` | Telestrat Hyper-Basic cartridge | optional | no | `Hyper-Basic 2.0b`, 16384, `f5f70a0eb59f8cd6c261e179ae78ef906f68ed63`, `1d96ab50`, ideal |
| `oric.teleass` | Telestrat Teleass cartridge | optional | no | `Teleass`, 16384, `9e9af51dae3199cccf49ab3f0d47e2b9be4ba97d`, `68b0fde6`, ideal |
| `oric.telematic` | Telestrat Telematic cartridge | optional | no | `Telematic 2.0b`, 8192, `35f92a0477a88f5cf564971125047ffcfa02ec10`, `94358dc6`, ideal |

## Dragon (`dragon`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dragon.d32` | Dragon 32 BASIC | **required** | no | `d32.rom`, 16384, `f2dab125673e653995a83bf6b793e3390ec7f65a`, `e3879310`, ideal |
| `dragon.d64_1` | Dragon 64 BASIC (32K mode) | optional | no | `d64_1.rom`, 16384, `f119506eaa3b4b70b9aa0dd83761e8cbe043d042`, `60a4634c`, ideal |
| `dragon.d64_2` | Dragon 64 BASIC (64K mode) | optional | no | `d64_2.rom`, 16384, `e3c8986bb1d44269c4587b04f1ca27a70b0aaa2e`, `17893a42`, ideal |
| `dragon.dragondos` | DragonDOS 1.0 | **required** | no | `ddos10.rom`, 8192, `a8918c71d319237c1e3155bb38620acb114a80bc`, `b44536f6`, ideal |
| `dragon.superdos` | SuperDOS E6 | optional | no | `sdose6.rom`, 8192, `ef157016386ed463374de6bac84d1f8ce654ed80`, `8c1d6c45`, ideal |
| `coco.bas12` | Color BASIC 1.2 (Tandy Color Computer) | optional | no | `bas12.rom`, 8192, `0f14dc46c647510eb0b7bd3f53e33da07907d04f`, `54368805`, ideal |
| `coco.extbas11` | Extended Color BASIC 1.1 (Tandy Color Computer) | optional | no | `extbas11.rom`, 8192, `ad927fb4f30746d820cb8b860ebb585e7f095dea`, `a82a6254`, ideal |
| `coco.disk11` | Disk BASIC 1.1 (RS-DOS, Tandy Color Computer) | optional | no | `disk11.rom`, 8192, `10bdc5aa2d7d7f205f67b47b19003a4bd89defd1`, `0b9c5415`, ideal |
| `coco3.coco3` | Color Computer 3 Super Extended BASIC (NTSC) | optional | no | `coco3.rom`, 32768, `e0d82953fb6fd03768604933df1ce8bc51fc427d`, `b4c88d6c`, ideal |
| `coco3.coco3p` | Color Computer 3 Super Extended BASIC (PAL) | optional | no | `coco3p.rom`, 32768, `631e383068b1f52a8f419f4114b69501b21cf379`, `ff050d80`, ideal |
| `dragon.alpha_ba` | Dragon 64 BASIC, 32K mode, later version (Dragon 200, Tano Dragon, Dragon Professional) | optional | no | `alpha_ba.rom`, 16384, `1983b4fb398e3dd9668d424c666c5a0b3f1e2b69`, `84f68bf9`, ideal |
| `dragon.d200e_1` | Dragon 200-E BASIC (32K mode) | optional | no | `d200e_1.rom`, 16384, `628543ee8b47a56df2b2175cfb763c0051517b90`, `95af0a0a`, ideal |
| `dragon.d200e_2` | Dragon 200-E BASIC (64K mode) | optional | no | `d200e_2.rom`, 16384, `c25632f3c2cfd1af3ee26b2f233a1ce1eccc365d`, `48b985df`, ideal |
| `dragon.d200e_chars` | Dragon 200-E character generator | optional | no | `d200e_chars.rom`, 4096, `da5b756ba2a9c9ecebaa7daa8ba8bfd984d56a6f`, `565724bc`, ideal |
| `dragon.alpha_boot` | Dragon Professional (Alpha) boot ROM | optional | no | `alpha_bt_10.rom`, 8192, `4a5851aa66eb426e9bb0bba196f1e02d48156068`, `c3dab585`, ideal<br>`alpha_bt_04.rom`, 8192, `69ea376dbc7418f69e9e809b448d22a4de012344`, `d6172b56`, acceptable |
| `coco.cp400` | Prologica CP 400 BASIC | optional | no | `cp400bas.rom`, 16384, `292c545da3c77978e043b00a3dbc317201d18c3b`, `878396a5`, ideal |
| `coco.cp450` | Prologica CP 450 Basic Disco 1.0 | optional | no | `cp450dsk.rom`, 8192, `827697fa5b755f5dc1efb054cdbbeb04e405405b`, `e9ad60a0`, ideal |
| `coco.mx1600_bas` | Dynacom MX-1600 BASIC | optional | no | `mx1600bas.rom`, 8192, `70a464edf3a654ed4ffe687e6dee4f0d2acc758b`, `d918156e`, ideal |
| `coco.mx1600_ext` | Dynacom MX-1600 Extended BASIC | optional | no | `mx1600extbas.rom`, 8192, `9079a477c3f22e46cebb1e68b61df5bd607c71a4`, `322a3d58`, ideal |
| `coco.lz64_bas` | LZ Color 64 BASIC | optional | no | `lzcolor64bas.rom`, 8192, `ad1beef9d6f095ada69f91d0b8ad75985172d86f`, `b0717d71`, ideal |
| `coco.lz64_ext` | LZ Color 64 Extended BASIC | optional | no | `lzcolor64extbas.rom`, 8192, `7252de9df405ade453282e992eb1f1910adc8e50`, `d1b1560d`, ideal |
| `coco.cd6809_bas` | Codimex CD-6809 BASIC (1984) | optional | no | `cd6809bas84.rom`, 8192, `5cb5f1ffc983a85ba92af68b1d571b270f6db559`, `8a9971da`, ideal<br>`cd6809bas83.rom`, 8192, `c0fd689119e2619ec226a2d67aeeb32070c14e38`, `f8e64142`, acceptable |
| `coco.cd6809_ext` | Codimex CD-6809 Extended BASIC (1984) | optional | no | `cd6809extbas84.rom`, 8192, `d572ce4497c115af53d2b0feeb52d3c7a7fec175`, `8dc853e2`, ideal<br>`cd6809extbas83.rom`, 8192, `0cd4a3d9e4af1d0176964e35e3d15a9fa0e68ac4`, `e5d5aa15`, acceptable |
| `coco.cd6809_disk` | Codimex CD-6809 Disk BASIC | optional | no | `cd6809dsk.rom`, 8192, `9b2eec25188bed4326b84739a666435884e4ddf4`, `3c35bda8`, ideal |
| `coco.ms1600` | Micro-SEP 1600 BASIC | optional | no | `ms1600.rom`, 32768, `6e709b8b44aa34a3235a889eb1c3615c0235c3d0`, `66f0fafc`, ideal |

## Dragon Beta (`dragonbeta`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dragonbeta.boot` | Dragon Beta boot ROM (OS-9, 15.6.84) | **required** | no | `beta_bt.rom`, 16384, `141d9fcd2d187c305dff83fce2902a30072aed76`, `4c54c1de`, ideal |
| `dragonbeta.chars` | Dragon Beta character generator | **required** | no | `betachar.rom`, 8192, `8e2090d471dd97a53785a7f44a49d3c8c85b41f2`, `ca79d66c`, ideal |

## Commodore 16/Plus 4 (`c16`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `c16.kernal` | KERNAL (PAL) | **required** | no | `KERNAL 318004-05`, 16384, `7c7e07f016391174a557e790c4ef1cbe33512cdb`, `71c07bd4`, ideal<br>`KERNAL 318004-01`, 16384, `3c77caf72914c1c0a0875b3a7f6935cd30c54201`, `dbdc3319`, acceptable |
| `c16.kernal.ntsc` | KERNAL (NTSC) | optional | no | `KERNAL 318005-05`, 16384, `a3d9e5be091b98de39a046ab167fb7632d053682`, `70295038`, ideal |
| `c16.basic` | BASIC 3.5 | **required** | no | `BASIC 318006-01`, 16384, `161c96b4ad20f3a4f2321808e37a5ded26a135dd`, `74eaae87`, ideal |
| `c16.3plus1.lo` | 3-plus-1 ROM ($8000, Plus/4) | optional | no | `3-plus-1 317053-01`, 16384, `3b69f6e7cb4c18bb08e203fb18b7dabfa853390f`, `4fd1d8cb`, ideal |
| `c16.3plus1.hi` | 3-plus-1 ROM ($C000, Plus/4) | optional | no | `3-plus-1 317054-01`, 16384, `0ad7ac2db7da692d972e586ca0dfd747d82c7693`, `109de2fc`, ideal |
| `c16.1541ii` | 1541-II DOS ROM | optional | no | `1541-II DOS 251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `c16.1551` | 1551 DOS ROM | optional | no | `1551 DOS 318008-01`, 16384, `fae3c788ad9a6cc2dbdfbcf6c0264b2ca921d55e`, `6d16d024`, ideal |
| `c16.1541` | 1541 DOS ROM | optional | no | `1541 DOS 325302-01 + 901229-05`, 16384, `ab16f56989b27d89babe5f89c5a8cb3da71a82f0`, `57224cde`, ideal |

## Commodore VIC-20 (`vic20`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vic20.kernal.pal` | KERNAL (PAL) | optional | no | `KERNAL 901486-07 (PAL)`, 8192, `ce0137ed69f003a299f43538fa9eee27898e621e`, `4be07cb4`, ideal |
| `vic20.kernal.ntsc` | KERNAL (NTSC) | optional | no | `KERNAL 901486-06 (NTSC)`, 8192, `06de7ec017a5e78bd6746d89c2ecebb646efeb19`, `e5e7c174`, ideal |
| `vic20.kernal.vic1001` | VIC-1001 KERNAL | optional | no | `KERNAL 901486-02 (VIC-1001)`, 8192, `c9ead45e6674d1042ca6199160e8583c23aeac22`, `336900d7`, ideal<br>`KERNAL NEC P22081-206 (VIC-1001)`, 8192, `cb3e2f6e661ea7f567977751846ce9ad524651a3`, `b2a60662`, acceptable |
| `vic20.basic` | BASIC V2 | optional | no | `BASIC 901486-01`, 8192, `587d1e90950675ab6b12d91248a3f0d640d02e8d`, `db4c43c1`, ideal |
| `vic20.chargen` | Character ROM | optional | no | `Character ROM 901460-03`, 4096, `4fd85ab6647ee2ac7ba40f729323f2472d35b9b4`, `83e032a6`, ideal |
| `vic20.chargen.vic1001` | VIC-1001 character ROM | optional | no | `Character ROM 901460-02 (VIC-1001)`, 4096, `dae61ac03065aa2904af5c123ce821855898c555`, `fcfd8a4b`, ideal<br>`Character ROM NEC P22101-207 (VIC-1001)`, 4096, `f403f0b0ce5922bd61bbd768bdd6f0b38e648c9f`, `d808551d`, acceptable |
| `vic20.superexpander` | Super Expander ROM | optional | no | `Super Expander VIC-1211A (4K at $A000)`, 4096, `aa92ac00a945d8496d7f2bf1c869736ee840d7c5`, `c576ba40`, ideal |
| `vic20.1541ii` | 1541-II DOS ROM | optional | no | `1541-II DOS 251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `vic20.1541.c000` | 1541 DOS ROM ($C000) | optional | no | `1541 DOS 325302-01`, 8192, `8e0547430135ba462525c224e76356bd3d430f11`, `29ae9752`, ideal |
| `vic20.1541.e000` | 1541 DOS ROM ($E000) | optional | no | `1541 DOS 901229-05`, 8192, `f5d60777440829e46dc91285e662ba072acd2d8b`, `361c9f37`, ideal<br>`1541 DOS 901229-03`, 8192, `03d17bd745066f1ead801c5183ac1d3af7809744`, `9126e74a`, acceptable |

## Electron (`electron`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `electron.os` | Electron OS 1.00 | **required** | no | `OS 1.00 (I/O pages as read)`, 16384, `2863b45dc880a7ed91ad9828795a3eb5ed0bcdd4`, `0886741b`, ideal<br>`OS 1.00 (I/O pages zero)`, 16384, `a48b8fa0cfb09140e808ac8a187316c605a0b32e`, `bf63fb1f`, ideal<br>`OS 1.00 (I/O pages as read)`, 16384, `9f110b21d64dd6fa8f76c47109540de57d9ea310`, `d61135d7`, ideal<br>`OS 1.00 and BASIC II, the 32K chip (MAME's os_basic.ic2)`, 32768, `4a66c83aba07d0a8e76ed8a5545af04e11c19fdc`, `b997f9cb`, ideal |
| `electron.os300` | Slogger OS 3.00 (the Master RAM Board's) | optional | no | `OS 3.00`, 16384, `e759e77efd8073c74a04b3907adcca4c6edd1cc8`, `d3e02573`, ideal<br>`OS 3.00 (MAME's)`, 16384, `165e42ff4164a842e56f08ebd420d5027af99fdd`, `f80a0cea`, ideal |
| `electron.basic` | BASIC II | **required** | no | `BASIC II`, 16384, `4a7393f3a45ea309f744441c16723e2ef447a281`, `79434781`, ideal |
| `electron.plus1` | Plus 1 expansion ROM (Expansion 1.00) | **required** | no | `Expansion 1.00`, 4096, `2de04ab7c81414d6c9c967f965c53fc276392463`, `ac30b0ed`, ideal |
| `electron.adfs` | Plus 3 ADFS 1.00 | optional | no | `ADFS 1.00`, 16384, `e7c7a1094d50a3579751df2007269067c8ff6812`, `3289bdc6`, ideal |
| `electron.dfs` | ACP 1770 DFS (for the Plus 3) | optional | no | `ACP DFS 2.20`, 16384, `eaf340b64a0a747ec479e575cc7b07cf928fd845`, `c869b2de`, ideal |
| `electron.pegasus400` | Slogger Pegasus 400 DFS | optional | no | `Pegasus 400 DFS 1.02`, 16384, `fb6c3adc719b1a2034ec15fc41ecc10345885449`, `52d4c45d`, ideal |
| `electron.ap_adfs` | P.R.E.S. ADFS 1.15 (the Advanced Plus 3's) | optional | no | `ADFS 1.15`, 16384, `32007425058a7b0f8bd5c17b3c22552aa3a03eca`, `8f81edc3`, ideal |
| `electron.ap_dfs` | ACP 1770 DFS (the Advanced Plus 4's) | optional | no | `ACP 1770 DFS 2.20 (MAME's)`, 16384, `666f5dc77724ae5c625d2134b34dcee78073f0e3`, `c42ef768`, ideal<br>`Advanced Plus 4 (TOSEC's)`, 16384, `99449db032a16795efa28c211d8a257ec36c1eae`, `f3dc9bc5`, acceptable<br>`ACP DFS 2.20`, 16384, `eaf340b64a0a747ec479e575cc7b07cf928fd845`, `c869b2de`, acceptable |
| `electron.abr_utils` | ABR utilities (its battery RAM's contents as sold) | optional | no | `ABR utilities 1.10`, 16360, `b0066d9ee83a9144eb5942f106776174ae5df0d9`, `e5aec5c1`, ideal<br>`ABR utilities 1.04`, 16384, `be245a32bba1f18614963587a61bcb622f404c95`, `2c009b06`, acceptable |
| `electron.sp0256al2` | SP0256-AL2 speech ROM (the Voxbox's) | optional | no | `SP0256-AL2`, 2048, `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc`, `b504ac15`, ideal |
| `electron.cumana` | Cumana Floppy Disc System DFS 1.00 | optional | no | `Cumana DFS 1.00`, 16384, `d6f7af671bf78b3ea7b9a235d47ef8b22b9bee31`, `3d351cee`, ideal |
| `electron.sndexp` | Sound Expansion v1.00 ROM | optional | no | `Sound Expansion 1.00`, 8192, `9f570abbff97e6615a29c9d2de5ec9f37d22c564`, `01a43480`, ideal |
| `electron.sndexp3` | Sound Expansion v3.0 ROM | optional | no | `Sound Expansion 3.0`, 16384, `2e409b92c97cda34ff25c2951e5f799125fe7e32`, `65ebfb98`, ideal |

## MSX (`msx`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `msx.bios_eu` | MSX1 BIOS and BASIC, European (32K) | optional | no | `Sony HB-75P (UK; also the CX5M, HB-55P, MPC-100, HC-7GB, ML-F80, V-20)`, 32768, `8963fc041975f31dc2ab1019cfdd4967999de53e`, `e9ccd789`, ideal<br>`Philips VG-8020 (international; also the HX-51I, FC-200)`, 32768, `829c00c3114f25b3dae5157c0a238b52a3ac37db`, `8205795e`, acceptable<br>`Philips VG-8000 / VG-8010`, 32768, `42252cf87deeb58181a7bfec7c874190a1351779`, `efd970b0`, acceptable<br>`Sony HB-10P / HB-101P / HB-201P / HB-501P`, 32768, `5e7c8eab238712d1e18b0219c0f4d4dae180420d`, `0f488dd8`, acceptable<br>`Toshiba HX-10`, 32768, `4dad9de7c28b452351cc12910849b51bd9a37ab3`, `5486b711`, acceptable<br>`Philips VG-8020/20`, 32768, `e998f0c441f4f1800ef44e42cd1659150206cf79`, `a317e6b4`, acceptable<br>`Spectravideo SVI-738`, 32768, `c53b3f2c00f31683914f7452f3f4d94ae2929c0d`, `ad007d62`, acceptable<br>`Sony HB-75D (German keyboard)`, 32768, `38a645febd0e0fe86d594f27c2d14be995acc730`, `7e2b32dd`, acceptable<br>`Sony HB-75F (French keyboard)`, 32768, `7a4ecfad3edf3acdb21cd4365870f1917c00bb19`, `999f07c0`, acceptable<br>`Philips VG-8020F (French keyboard)`, 32768, `ae4a6632d4456ef44603e72f5acd5bbcd6c0d124`, `70ce2d45`, acceptable |
| `msx.bios_us` | MSX1 BIOS and BASIC, American (32K) | optional | no | `Yamaha CX5MU`, 32768, `706dd67036baeec7127e4ccd8c8db8f6ce7d0e4c`, `e2242b53`, ideal<br>`Spectravideo SVI-728`, 32768, `ea6a82cf8c6e65eb30b98755c8577cde8d9186c0`, `1ce9246c`, acceptable |
| `msx.bios_jp` | MSX1 BIOS and BASIC, Japanese (32K) | optional | no | `National CF-2700 (also the CF-1200, CF-3000, CF-3300, FS-1300)`, 32768, `c7a2c5baee6a9f0e1c6ee7d76944c0ab1886796c`, `5ad03407`, ideal<br>`Sony HB-10 / HB-701, National CF-2000, Pioneer PX-V60`, 32768, `302afb5d8be26c758309ca3df611ae69cced2821`, `ee229390`, acceptable |
| `msx.disk` | MSX disk ROM (16K: Disk BASIC and the MSX-DOS kernel, for the WD2793 at &7FF8, Sony's and Philips's) | optional | no | `Philips NMS 8245 (double-sided drives)`, 16384, `c3f3ca454d66a0bc791f1d4b60e6857b44eb8755`, `0cb81074`, ideal<br>`Philips NMS 8250 (double-sided drives)`, 16384, `c3efedda7ab947a06d9345f7b8261076fa7ceeef`, `ca3307d3`, acceptable<br>`Sony HB-F500P (double-sided drives)`, 16384, `1566532146fcfc28c707753777c66585dc12418a`, `b3a9fa40`, acceptable<br>`Sony HB-701FD (its drive single-sided: 720K disks don't read)`, 16384, `be86a0c2004142f2e8b7d65bf03733cc3d041ec1`, `6a6b7617`, acceptable<br>`Philips VG-8235 (its drive single-sided: 720K disks don't read)`, 16384, `8954e59aa79310c7b719ecf0cde1e82fb731dcd1`, `51daeb25`, acceptable |
| `msx.8245` | Philips NMS 8245 system ROM: BIOS, BASIC, sub-ROM and disk ROM (MSX2, 64K) | optional | no | `NMS8245SystemROM1.08.bin`, 65536, `cc57c1dcd7249ea9f8e2547244592e7d97308ed0`, `69d5cbe6`, ideal |
| `msx.a1` | Panasonic FS-A1 system ROM: BIOS, BASIC, sub-ROM and firmware (MSX2, 128K) | optional | no | `Panasonic_FS-A1_firmware.rom`, 131072, `7bbe3f355d3129592268ae87f40ea7e3ced88f98`, `4d6dae42`, ideal |
| `msx.xd` | Sony HB-F1XD BIOS and MSX BASIC (MSX2) | optional | no | `hb-f1xd_basic-bios2.rom`, 32768, `4ce41fcc1a603411ec4e99556409c442078f0ecf`, `ba81b3dd`, ideal |
| `msx.xdsub` | Sony HB-F1XD sub-ROM (MSX2) | optional | no | `hb-f1xd_msx2sub.rom`, 16384, `0fbd45ef3dd7bb82d4c31f1947884f411f1ca344`, `43e7a7fc`, ideal |
| `msx.xddisk` | Sony HB-F1XD disk ROM (WD2793) | optional | no | `hb-f1xd_disk.rom`, 16384, `12f2cc79b3d09723840bae774be48c0d721ec1c6`, `54c73ad6`, ideal |
| `msx.wx` | Panasonic FS-A1WX BIOS and MSX BASIC (MSX2+) | optional | no | `fs-a1wx_basic-bios2p.rom`, 32768, `e90f80a61d94c617850c415e12ad70ac41e66bb7`, `19771608`, ideal |
| `msx.plus_sub` | MSX2+ sub-ROM (the FS-A1WX's; the HB-F1XV's is the same) | optional | no | `fs-a1wx_msx2psub.rom`, 16384, `fe0254cbfc11405b79e7c86c7769bd6322b04995`, `b8ba44d3`, ideal |
| `msx.wxdisk` | Panasonic FS-A1WX disk ROM (TC8566AF) | optional | no | `fs-a1wx_disk.rom`, 16384, `bb59c849898d46a23fdbd0cc04ab35088e74a18d`, `905daa1b`, ideal |
| `msx.wxfont` | Panasonic FS-A1WX kanji font (JIS levels 1 and 2) | optional | no | `fs-a1wx_kanjifont.rom`, 262144, `5aff2d9b6efc723bc395b0f96f0adfa83cc54a49`, `1f6406fb`, ideal |
| `msx.wxkanji` | Panasonic FS-A1WX Kanji BASIC | optional | no | `fs-a1wx_kanjibasic.rom`, 32768, `1ef3956f7f918873fb9b031339bba45d1e5e5878`, `a068cba9`, ideal |
| `msx.xv` | Sony HB-F1XV BIOS and MSX BASIC (MSX2+) | optional | no | `f1xvbios.rom`, 32768, `174c9254f09d99361ff7607630248ff9d7d8d4d6`, `2c7ed27b`, ideal |
| `msx.xvdisk` | Sony HB-F1XV disk ROM (WD2793) | optional | no | `f1xvdisk.rom`, 16384, `5a4e7dbbfb759109c7d2a3b38bda9c60bf6ffef5`, `04e4e533`, ideal |
| `msx.xvfont` | Sony HB-F1XV kanji font (JIS levels 1 and 2) | optional | no | `f1xvkfn.rom`, 262144, `218d91eb6df2823c924d3774a9f455492a10aecb`, `7016dfd0`, ideal |
| `msx.xvkanji` | Sony HB-F1XV Kanji BASIC | optional | no | `f1xvkdr.rom`, 32768, `dcc3a67732aa01c4f2ee8d1ad886444a4dbafe06`, `b4fc574d`, ideal |
| `msx.fmbasic` | MSX-MUSIC ROM: FM BASIC and the music BIOS (the FS-A1WX's; the HB-F1XV's is the same) | optional | no | `fs-a1wx_fmbasic.rom`, 16384, `aad42ba4289b33d8eed225d42cea930b7fc5c228`, `5c32eb29`, ideal |
| `msx.fmpac` | Panasoft FM-PAC, the FM music cartridge (64K) | optional | no | `fmpac.rom`, 65536, `9d789166e3caf28e4742fe933d962e99618c633d`, `0e84505d`, ideal |
| `msx.st` | Panasonic FS-A1ST firmware: every ROM but the kanji font (MSX turbo R, 4 MB) | optional | no | `a1stfirm.rom`, 4194304, `c212b11fda13f83dafed688c54d098e7e47ab225`, `139ac99c`, ideal |
| `msx.gt` | Panasonic FS-A1GT firmware: every ROM but the kanji font (MSX turbo R, 4 MB) | optional | no | `a1gtfirm.rom`, 4194304, `e779c338eb91a7dea3ff75f3fde76b8af22c4a3a`, `feefeadc`, ideal |
| `msx.cb2eu` | C-BIOS 0.29a, MSX2 European (free) | optional | yes | `cbios_main_msx2_eu.rom`, 32768, `d6aad8b5f84fe1dcd3f9018b81aa0ff3e30e4886`, `6e759b75`, ideal |
| `msx.cb2jp` | C-BIOS 0.29a, MSX2 Japanese (free) | optional | yes | `cbios_main_msx2_jp.rom`, 32768, `47cc280f0d8b0611fdb1069e6fd7b854cae93546`, `0c2d6b99`, ideal |
| `msx.cbplus` | C-BIOS 0.29a, MSX2+ (free) | optional | yes | `cbios_main_msx2+.rom`, 32768, `eedb8e7fa7a3add746b76a87077b3af8c2fc07aa`, `e918900e`, ideal |
| `msx.cbsub` | C-BIOS 0.29a sub-ROM for MSX2 and MSX2+ (free) | optional | yes | `cbios_sub.rom`, 16384, `2fcb40413e7d373f0f2dbdc815ce18746ddf3684`, `5466ccb6`, ideal |
| `msx.cbmusic` | C-BIOS 0.29a's MSX-MUSIC ROM, MSX2+ (free) | optional | yes | `cbios_music.rom`, 16384, `5c5eb001e6a1fe29edb7abd428a3967bb388e5db`, `15c6ce2b`, ideal |
| `msx.cb2logo` | C-BIOS 0.29a logo ROM, MSX2 (free) | optional | yes | `cbios_logo_msx2.rom`, 16384, `d4e5b98ce23573669fb44447582d656e390791c0`, `41b12c7b`, ideal |
| `msx.cbpluslogo` | C-BIOS 0.29a logo ROM, MSX2+ (free) | optional | yes | `cbios_logo_msx2+.rom`, 16384, `db2635ef7e3f8589518dca65f2e3b515edc5372d`, `317d41cf`, ideal |
| `msx.cbios_main_eu` | C-BIOS 0.29a, MSX1 European (free) | optional | yes | `cbios_main_msx1_eu.rom`, 32768, `baf2e9c69252fd9b350b488d89c71887b9d05eec`, `2e9d4baa`, ideal |
| `msx.cbios_main` | C-BIOS 0.29a, MSX1 international, 60 Hz (free) | optional | yes | `cbios_main_msx1.rom`, 32768, `2f997e8a57528518c82ab3693fdae243dbbcc508`, `4532c882`, ideal |
| `msx.cbios_main_jp` | C-BIOS 0.29a, MSX1 Japanese (free) | optional | yes | `cbios_main_msx1_jp.rom`, 32768, `933719a975a62395068b0a251dd4395b67217630`, `296d77a3`, ideal |
| `msx.cbios_logo` | C-BIOS 0.29a's logo ROM, MSX1 (free) | optional | yes | `cbios_logo_msx1.rom`, 16384, `9fbbe400dbaf186aeba42e170d9424b032412c42`, `88e2b691`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## Sord M5 (`m5`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `m5.monitor_jp` | Sord M5 monitor ROM, Japanese (8K: sordjap.ic21) | optional | no | `sordjap.ic21 (MAME's m5)`, 8192, `b0a4b3658fde68cb1f344dfb095bac16a78e9b3e`, `92cf9353`, ideal |
| `m5.monitor_eu` | Sord M5 monitor ROM, European (8K: sordint.ic21) | optional | no | `sordint.ic21 (MAME's m5p)`, 8192, `ac042c4ae8272ad6abe09ae83492ef9a0026d0b2`, `78848d39`, ideal |
| `m5.fd5` | FD-5 disk unit ROM (16K: its own Z80, uPD765 and 3-inch drive) | optional | no | `sordfd5.rom (MAME's m5)`, 16384, `b729500d3d2b2e807d384d44b76ea5ad23996f4a`, `7263bbc5`, ideal |
| `m5.basic_i` | BASIC-I cartridge (8K), put in for a tape that is started | optional | no | `BASIC-I (198x)(Sord)(JP)`, 8192, `d11f7623919ee593e275e9f00f8a4acf7aed3cf5`, `9a98e6ce`, ideal |
| `m5.basic_f` | BASIC-F cartridge (20K), put in for a tape or disk in BASIC-F, and part of the 64KBF module | optional | no | `BASIC-F (198x)(Sord)(JP)`, 20480, `9942b8f05a441b5dee7ab31ec5b8a643f7e268b8`, `47be051f`, ideal |
| `m5.krx_2` | 64KRX module: windows and BASIC-F's third part (8K) | optional | no | `krx_rom2.rom (MAME's 64krx)`, 8192, `cd67d65fb51cdb3a47cc8350a878a77360a353c8`, `5af18fbd`, ideal |
| `m5.krx_4` | 64KRX module: BASIC-F (16K) | optional | no | `krx_rom4.rom (MAME's 64krx)`, 16384, `be930946e7cd5f0f3e803792906e087cce122703`, `27ffb883`, ideal |
| `m5.basic_g` | BASIC-G cartridge (16K), put in for a tape in BASIC-G, and part of the 64KRX module | optional | no | `BASIC-G (198x)(Sord)(JP)`, 16384, `071fa84c7b10d9d7841c504564825609ebf66140`, `107b5ddc`, ideal |
| `m5.krx_6` | 64KRX module: MSX BASIC, first part (16K) | optional | no | `krx_rom6.rom (MAME's 64krx)`, 16384, `d8bf96fc4016e245fd84d713fd988dd503a38d0b`, `4d6e9c1a`, ideal |
| `m5.krx_7` | 64KRX module: MSX BASIC, second part (16K) | optional | no | `krx_rom7.rom (MAME's 64krx)`, 16384, `9527236af9dd0db25498f4029793703ba8672af5`, `4ef7830a`, ideal |
| `m5.brno` | Brno board: its own ROM and BASIC-I (16K) | optional | no | `brno_rom12.rom (MAME's m5p_brno)`, 16384, `91f6ba97e85a2b3a317689635d425ee97413bbe3`, `cac52406`, ideal |

## Sinclair ZX80 (`zx80`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `zx80.rom` | ZX80 4K ROM (Integer BASIC) | **required** | no | `ZX80 4K ROM`, 4096, `b6769a3197c77009e0933e038c15b43cf4c98c7a`, `4c7fc597`, ideal |
| `zx80.rom8k` | ZX81 8K ROM (for the 8K upgrade) | optional | no | `ZX81 8K ROM`, 8192, `a0ade36540561cc1691bb6f0c42ceae12484a102`, `fcbbd617`, ideal |

## Sinclair ZX81 (`zx81`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `zx81.rom` | Sinclair ZX81 / Timex Sinclair 1000 BASIC ROM | **required** | no | `ZX81 first edition (zx81.rom)`, 8192, `a0ade36540561cc1691bb6f0c42ceae12484a102`, `fcbbd617`, ideal<br>`ZX81 second edition (zx81a.rom)`, 8192, `7b143ee964e9ada89d1f9e88f0bd48d919184cfc`, `4b1dd6eb`, acceptable<br>`ZX81 third edition (zx81b.rom)`, 8192, `c6d8e06cb936989f6e1cc7a56d1f092da854a515`, `522c37b8`, acceptable |
| `zx81.ts1500` | Timex Sinclair 1500 BASIC ROM (required for TS1500) | optional | no | `TS1500 (ts1500_d2364c_649.u2)`, 8192, `3eb437359221b4406d236085ec66fa02278e7495`, `7dd19c48`, ideal |
| `zx81.rom_larken` | Later Sinclair ZX81 BASIC ROM (second or third edition; required for the Larken disk) | optional | no | `ZX81 second edition (zx81a.rom)`, 8192, `7b143ee964e9ada89d1f9e88f0bd48d919184cfc`, `4b1dd6eb`, ideal<br>`ZX81 third edition (zx81b.rom)`, 8192, `c6d8e06cb936989f6e1cc7a56d1f092da854a515`, `522c37b8`, ideal |
| `zx81.larken` | Larken LDOS 2 KB EPROM (required for the Larken disk system) | optional | no | `Larken LDOS (larken81.rom)`, 2048, `94320d9a265730a74de8f360d2cb66a4c851c45d`, `6acddab9`, ideal |
| `zx81.lambda` | Lambda 8300 BASIC ROM (required for the Lambda 8300) | optional | no | `Lambda 8300 (lambda.rom)`, 8192, `9b22daf2f3a991aa6a358ef95b091654c3ca1bdf`, `8a49b2c3`, ideal |
| `zx81.lambdafont` | Lambda 8300 character generator (required for the Lambda 8300) | optional | no | `Lambda 8300 (8300_fnt.bin)`, 512, `34a7a5afee511dc8bba28eccf305c873d80a557a`, `6bd0408c`, ideal |
| `zx81.tk85` | Microdigital TK85 BASIC ROM, 10K (required for the TK85) | optional | no | `TK85 (tk85.rom)`, 10240, `7b961a1733fc047eb682150a32e17bca10a018d2`, `8972d756`, ideal |
| `zx81.ringo470` | Ringo R-470 BASIC ROM (required for the Ringo) | optional | no | `Ringo R-470 (ringo470.rom)`, 8192, `191c4994adfffe4f83b98dc3959dde2724b1dbac`, `b9c5abec`, ideal |

## Apple II (`apple2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `apple2.integer_e0` | apple2_341-0001-00.e0 | optional | no | `apple2_341-0001-00.e0`, 2048, `bf32195efcb34b694c893c2d342321ec3a24b98f`, `c0a4ad3b`, ideal |
| `apple2.integer_e8` | apple2_341-0002-00.e8 | optional | no | `apple2_341-0002-00.e8`, 2048, `9767d92d04fc65c626223f25564cca31f5248980`, `a99c2cf6`, ideal |
| `apple2.integer_f0` | apple2_341-0003-00.f0 | optional | no | `apple2_341-0003-00.f0`, 2048, `f268022da555e4c809ca1ae9e5d2f00b388ff61c`, `62230d38`, ideal |
| `apple2.monitor` | apple2_341-0004-00.f8 | optional | no | `apple2_341-0004-00.f8`, 2048, `52a18bd578a4694420009cad7a7a5779a8c00226`, `020a86d0`, ideal |
| `apple2.applesoft_d0` | apple2_apple2jp_341-0011.d0 | optional | no | `apple2_apple2jp_341-0011.d0`, 2048, `0287ebcef2c1ce11dc71be15a99d2d7e0e128b1e`, `6f05f949`, ideal |
| `apple2.applesoft_d8` | apple2_apple2jp_341-0012.d8 | optional | no | `apple2_apple2jp_341-0012.d8`, 2048, `a75ce5aab6401355bf1ab01b04e4946a424879b5`, `1f08087c`, ideal |
| `apple2.applesoft_e0` | apple2_apple2jp_341-0013.e0 | optional | no | `apple2_apple2jp_341-0013.e0`, 2048, `8d82a1da63224859bd619005fab62c4714b25dd7`, `2b8d9a89`, ideal |
| `apple2.applesoft_e8` | apple2_apple2jp_341-0014.e8 | optional | no | `apple2_apple2jp_341-0014.e8`, 2048, `37501be96d36d041667c15d63e0c1eff2f7dd4e9`, `5719871a`, ideal |
| `apple2.applesoft_f0` | apple2_apple2jp_341-0015.f0 | optional | no | `apple2_apple2jp_341-0015.f0`, 2048, `e6bf91ed28464f42b807f798fc6422e5948bf581`, `9a04eecf`, ideal |
| `apple2.autostart` | apple2_341-0020-00.f8 | optional | no | `apple2_341-0020-00.f8`, 2048, `a28852ff997b4790e53d8d0352112c4b1a395098`, `079589c4`, ideal |
| `apple2.pravetz_f0` | apple2_prav82_pravetz82.f0 | optional | no | `apple2_prav82_pravetz82.f0`, 2048, `ce6e42e6c9a6c98e92522af7a6090cd04c56c778`, `e26d9d35`, ideal |
| `apple2.pravetz82_f8` | apple2_prav82_pravetz82.f8 | optional | no | `apple2_prav82_pravetz82.f8`, 2048, `db30bedec98305e31a14acb9e2a92be1c4853807`, `57547818`, ideal |
| `apple2.pravetz8m_d8` | apple2_prav8m_pravetz8m.d8 | optional | no | `apple2_prav8m_pravetz8m.d8`, 2048, `f7b1457b48fe6974c4de7e976df3a8fca6b7b661`, `654b6f7b`, ideal |
| `apple2.pravetz8m_f8` | apple2_prav8m_pravetz8m.f8 | optional | no | `apple2_prav8m_pravetz8m.f8`, 2048, `f6c0817ce37d2e2c43f482c339acaede0a73359b`, `5bab0a46`, ideal |
| `apple2.pravetz82_character` | pravetz82_chr.bin | optional | no | `pravetz82_chr.bin`, 2048, `b2074675d1890b5d1f0a14ed1758665f190ea3c7`, `c5d6bbc2`, ideal |
| `apple2.pravetz8m_character` | pravetz8m_chr.bin | optional | no | `pravetz8m_chr.bin`, 8192, `4db7544e049bc7aeab4b4da2f8ef9fbeb3ceff24`, `72244022`, ideal |
| `apple2.pravetz8c_character` | apple2e_prav8c_charrom.d20 | optional | no | `apple2e_prav8c_charrom.d20`, 8192, `934603a441c631bd841ea0d2ff39525474461e47`, `935212cc`, ideal |
| `apple2.iie_cd` | apple2e_342-0135-b.64 | optional | no | `apple2e_342-0135-b.64`, 8192, `523838c19c79f481fa02df56856da1ec3816d16e`, `e248835e`, ideal |
| `apple2.iie_ef` | apple2e_342-0134-a.64 | optional | no | `apple2e_342-0134-a.64`, 8192, `8895a4b703f2184b673078f411f4089889b61c54`, `fc3d59d8`, ideal |
| `apple2.enhanced_cd` | apple2e_apple2ee_342-0304-a.e10 | optional | no | `apple2e_apple2ee_342-0304-a.e10`, 8192, `3aecc56a26134df51e65e17f33ae80c1f1ac93e6`, `443aa7c4`, ideal |
| `apple2.enhanced_ef` | apple2e_apple2ee_342-0303-a.e8 | optional | no | `apple2e_apple2ee_342-0303-a.e8`, 8192, `afb09bb96038232dc757d40c0605623cae38088e`, `95e10034`, ideal |
| `apple2.iic_255` | apple2c_a2c.128 | optional | no | `apple2c_a2c.128`, 16384, `1a9b8aca5e32bb702ddb7791daddd60a89655729`, `f0edaa1b`, ideal |
| `apple2.iic_0` | apple2c_apple2c0_3420033a.256 | optional | no | `apple2c_apple2c0_3420033a.256`, 32768, `10767e96cc17bad0970afda3a4146564e6272ba1`, `c8b979b3`, ideal |
| `apple2.iic_3` | apple2c_apple2c3_342-0445-a.256 | optional | no | `apple2c_apple2c3_342-0445-a.256`, 32768, `5338d9baa7ae202457b6500fde5883dbdc86e5d3`, `bc5a79ff`, ideal |
| `apple2.iic_4` | apple2c_apple2c4_3410445b.256 | optional | no | `apple2c_apple2c4_3410445b.256`, 32768, `015061597c4cda7755aeb88b735994ffd2f235ca`, `06f53328`, ideal |
| `apple2.iic_plus` | 341-0625-a.256 | optional | no | `341-0625-a.256`, 32768, `1a27ae26966bbafd825d08ad1a24742d3e33557c`, `0b996420`, ideal |
| `apple2.laser128_860801` | laser 128 860801.bin | optional | no | `laser 128 860801.bin`, 32768, `ec163bb6e7e07cb256e0ed0f8d148cf85313e9f9`, `a88c2fcf`, ideal |
| `apple2.laser128_860915` | laser 128 860915.bin | optional | no | `laser 128 860915.bin`, 32768, `8fae95776c3d8a581c621cd258e118b8dfdb0cfd`, `8d1a181d`, ideal |
| `apple2.laser128_29` | laser 128 v2.9 870203.bin | optional | no | `laser 128 v2.9 870203.bin`, 32768, `d7be7ba05725111354e4bdbaaef620a2a8ea65f7`, `7e12fe93`, ideal |
| `apple2.laser128_30` | laser 128 v3.0 870320.bin | optional | no | `laser 128 v3.0 870320.bin`, 32768, `087e992548c2e9849d4262a0eb505548f846c7f5`, `145d39ff`, ideal |
| `apple2.laser128_33` | laser 128 v3.3 871212.bin | optional | no | `laser 128 v3.3 871212.bin`, 32768, `4e7195b941c51ba83d5ef16e1f78e3f62bccd8cd`, `3f5deffe`, ideal |
| `apple2.laser128_41` | laser 128 v4.1 870724.bin | optional | no | `laser 128 v4.1 870724.bin`, 32768, `f6dba711f0d727f1d13b0256f10ba62bde6d7f5b`, `ce087911`, ideal |
| `apple2.laser128_42` | laser 128 v4.2 870917.bin | optional | no | `laser 128 v4.2 870917.bin`, 32768, `cbd2f45c923725bfd57f8548e65cc80b13bc18da`, `39e59ed3`, ideal |
| `apple2.laser128_43` | laser 128 v4.3 871222.bin | optional | no | `laser 128 v4.3 871222.bin`, 32768, `3232f7036a68b996fd4126d5e19e855c4d5c64df`, `e091af13`, ideal |
| `apple2.laser128ex_45` | laser 128ex v4.5 880301.bin | optional | no | `laser 128ex v4.5 880301.bin`, 32768, `8bd5f82a501b1cf9d988c7207da81e514ca254b0`, `b67c8ba1`, ideal |
| `apple2.laser128ex_60` | laser 128ex v6.0 890214.bin | optional | no | `laser 128ex v6.0 890214.bin`, 32768, `64063485fc7bb8c169a84536aad10b5e3cb775a8`, `c5daa340`, ideal |
| `apple2.laser128ex2_61` | laser 128ex2 rom version 6.1.bin | optional | no | `laser 128ex2 rom version 6.1.bin`, 32768, `125754c1bd777d4c510f5239b96178c6f2e3236b`, `7f911c90`, ideal |
| `apple2.laser128_character` | laser 128 video rom vt27-0706-0.bin | optional | no | `laser 128 video rom vt27-0706-0.bin`, 8192, `693a0a66191465825b8f7b5e746b463f3000e9cc`, `7884cc0f`, ideal |
| `apple2.laser128_keyboard` | p8048ah-1114_27-0703-00-00.bin | optional | no | `p8048ah-1114_27-0703-00-00.bin`, 1024, `db6e59e3414b535f32d1a719273f6cc9859c05fd`, `46c7fe75`, ideal |
| `apple2.ace100` | ace100.rom | optional | no | `ace100.rom`, 12288, `8f2b3f2561788bebc7a805f620ec9e7ade973460`, `9d5ec94f`, ideal |
| `apple2.ace1000_d0` | 1331406.g10 | optional | no | `1331406.g10`, 2048, `20067d27eb3b5bb03e7b560e44383e0926e39cbb`, `bfdd3cc6`, ideal |
| `apple2.ace1000_d8` | 1331405.g8 | optional | no | `1331405.g8`, 2048, `7cf424e7adbc84a4aa6f11d0132bf494bbb6a247`, `2a63f50a`, ideal |
| `apple2.ace1000_e0` | 1331404.g7 | optional | no | `1331404.g7`, 2048, `0cd57b4a2a79e0fc7f35619edc1be00952947b82`, `1bee5169`, ideal |
| `apple2.ace1000_e8` | 1331403.g5 | optional | no | `1331403.g5`, 2048, `37501be96d36d041667c15d63e0c1eff2f7dd4e9`, `5719871a`, ideal |
| `apple2.ace1000_f0` | 1331402.g3 | optional | no | `1331402.g3`, 2048, `e6bf91ed28464f42b807f798fc6422e5948bf581`, `9a04eecf`, ideal |
| `apple2.ace1000_f8` | 1331401.g2 | optional | no | `1331401.g2`, 2048, `83d225dc3f1a7bd6901cc24cd02287402022469f`, `047d6fed`, ideal |
| `apple2.unitron_en` | unitron_en.d0 | optional | no | `unitron_en.d0`, 4096, `d17a15868dc875c67061c95ec53a6b2699d3a425`, `24d73c7b`, ideal |
| `apple2.unitron_pt` | unitron_pt.d0 | optional | no | `unitron_pt.d0`, 4096, `f6379aba9ac982850edc314c93a393844a3349ef`, `311beae6`, ideal |
| `apple2.unitron_e0` | unitron.e0 | optional | no | `unitron.e0`, 4096, `a2fd1223a3ca0cfee24a6afe66ea3c4c144dd98e`, `0d494efd`, ideal |
| `apple2.unitron_f0` | unitron.f0 | optional | no | `unitron.f0`, 4096, `78c57c0e00dfce7fdec9437fe2b4c25def447e5d`, `8e047c4a`, ideal |
| `apple2.ivelultra_1` | ultra1.bin | optional | no | `ultra1.bin`, 8192, `b41da28a40c3a22bc10a954a86716a1a2bae04a4`, `8ab49c1c`, ideal |
| `apple2.ivelultra_2` | ultra2.bin | optional | no | `ultra2.bin`, 4096, `a5b8adec37da91970c303905b5e2c4d1b715ee4e`, `1ac1e17e`, ideal |
| `apple2.mpf3_cd13` | rom_cd_u25_mos13_2764.bin | optional | no | `rom_cd_u25_mos13_2764.bin`, 8192, `3f91af61576d15abeb71e6da39bdf6a29c01100d`, `fccc5c7d`, ideal |
| `apple2.mpf3_ef13` | rom_ef_u26_mos13_2764.bin | optional | no | `rom_ef_u26_mos13_2764.bin`, 8192, `d83e109b121066bd529ef5d16ce9c94aaa28e5e3`, `56afe670`, ideal |
| `apple2.mpf3_ab13` | rom_ab_u24_mos13_2764.bin | optional | no | `rom_ab_u24_mos13_2764.bin`, 8192, `4a8033ad51b205f01f2b5056d61822391c7548eb`, `4c3ecb15`, ideal |
| `apple2.mpf3_cd11` | rom_cd_u25_mos11_2764.bin | optional | no | `rom_cd_u25_mos11_2764.bin`, 8192, `af3e0308396aefb6b633d653066bfdb2737ad6f4`, `3d507b48`, ideal |
| `apple2.mpf3_ef11` | rom_ef_u26_mos11_2764.bin | optional | no | `rom_ef_u26_mos11_2764.bin`, 8192, `5617b2a5ffe167aa4bf43dd7a24672b362a737ba`, `71b9783d`, ideal |
| `apple2.mpf3_ab11` | rom_ab_u24_mos11_2764.bin | optional | no | `rom_ab_u24_mos11_2764.bin`, 8192, `72cf1c86c048d554f9ae236e17e6f6dcb88d4de3`, `304b62e0`, ideal |
| `apple2.cec1_121_low` | ceci_u7.alt | optional | no | `ceci_u7.alt`, 32768, `ff9673f628390e9b0fb60732acc72b580200b5ae`, `23c87b3b`, ideal |
| `apple2.cec1_121_high` | ceci_u35.alt | optional | no | `ceci_u35.alt`, 32768, `db1ed69b2ed3280b1c90f76dbd637370d5bc11b0`, `a4f40181`, ideal |
| `apple2.cec1_11_low` | ceci_u7.tmm24256ap.bin | optional | no | `ceci_u7.tmm24256ap.bin`, 32768, `a2967b3a9a040a1c47eb0fea9a632b833cd1c060`, `2e3f73b0`, ideal |
| `apple2.cec1_11_high` | ceci_u35.tmm24256ap.bin | optional | no | `ceci_u35.tmm24256ap.bin`, 32768, `f4fd7ceda4c9ab9bc626d6abb76b7fd2b5faf2da`, `7f3ee968`, ideal |
| `apple2.cec1_test_low` | ceci_u7.selftest.bin | optional | no | `ceci_u7.selftest.bin`, 32768, `d2c716d0eb9f1c70e108d16c6a88d44b894e39fd`, `4b045a44`, ideal |
| `apple2.cece_low` | cece_u20.rom10.27256.bin | optional | no | `cece_u20.rom10.27256.bin`, 32768, `654588f15910a04934d3579b12c14cc44f8ffd47`, `51b92e5d`, ideal |
| `apple2.cece_high` | cece_u14.rom20.27256.bin | optional | no | `cece_u14.rom20.27256.bin`, 32768, `32d8ac440a59dc0d2096eadfca057c27c7ad9cc1`, `1bbc7f3a`, ideal |
| `apple2.cecg_low` | cecg_u28.rom1.27256.bin | optional | no | `cecg_u28.rom1.27256.bin`, 32768, `8d184aaa3bfa0cb5f6635f0bd063287356108f5b`, `ea0f14e1`, ideal |
| `apple2.cecg_high` | cecg_u29.rom2.27256.bin | optional | no | `cecg_u29.rom2.27256.bin`, 32768, `3cba4ffed1a34e7a50bed6cd7ba1befff150fd18`, `ae1cae24`, ideal |
| `apple2.cecm_low` | cecm_u8_st_27256fi_042f.bin | optional | no | `cecm_u8_st_27256fi_042f.bin`, 32768, `77ad9185607d65f05f3379f01445bb3fa33dbade`, `7a7ed6f0`, ideal |
| `apple2.cecm_high` | cecm_u35_st_27256fi_a53a.bin | optional | no | `cecm_u35_st_27256fi_a53a.bin`, 32768, `72fadc11a0f391973e784a2e6f8ea5156d3305eb`, `0ffd658b`, ideal |
| `apple2.cec2000_low` | cec2000_u34.rom1.27256.bin | optional | no | `cec2000_u34.rom1.27256.bin`, 32768, `55febac557de02afc6186ffa5dd2dcc33b58b0ef`, `d8e001a5`, ideal |
| `apple2.cec2000_high` | cec2000_u41.rom2.27256.bin | optional | no | `cec2000_u41.rom2.27256.bin`, 32768, `d271a204a782f383783376f536fcc94a06bd81f6`, `6d7074ce`, ideal |
| `apple2.tk3000` | tk3000.f4f6 | optional | no | `tk3000.f4f6`, 16384, `f163e5753c18ff0e812a448e8da406f102600edf`, `5b1e8ab2`, ideal |
| `apple2.ace2200_cd` | franklin_ace2000_rom_u2_p2_rev6.bin | optional | no | `franklin_ace2000_rom_u2_p2_rev6.bin`, 8192, `5bdb10089fbdadaee9772afa1f7439a51289636b`, `1ab6e4d3`, ideal |
| `apple2.ace2200_ef` | franklin_ace2000_rom_u3_p1_rev6.bin | optional | no | `franklin_ace2000_rom_u3_p1_rev6.bin`, 8192, `ec9de6da0ca6b6fd97fbef34eec64bf5c3c1b6c5`, `197f4936`, ideal |
| `apple2.ace2200_ab` | franklin_ace2000_rom_u1_p3_rev6_franklinrom.bin | optional | no | `franklin_ace2000_rom_u1_p3_rev6_franklinrom.bin`, 8192, `7ac8028bbf8cb7730f432e0bae32e364523555fb`, `5cc150a7`, ideal |
| `apple2.ace500` | franklin500-rom.bin | optional | no | `franklin500-rom.bin`, 32768, `7f82706adc0bfb5f60c207c81271eb0ba8510a11`, `376c9104`, ideal |
| `apple2.cec_characters_33` | ceci_u33.mx231024-0059.bin | optional | no | `ceci_u33.mx231024-0059.bin`, 131072, `01c787e150bf1378088a9333ec9338387aae0f50`, `a2a59f35`, ideal |
| `apple2.cec_characters_34` | ceci_u34.mx231024-0060.bin | optional | no | `ceci_u34.mx231024-0060.bin`, 131072, `dc4cbe19e202d2afb56998ff04255b3171b58e14`, `f23470ce`, ideal |
| `apple2.cec_characters_4` | cec_u4.c3001.531000.bin | optional | no | `cec_u4.c3001.531000.bin`, 131072, `6ee445c0e7938e2f5de796daac369eb297915129`, `d255ea01`, ideal |
| `apple2.cec_characters_7` | cec_u7.c3002.531000.bin | optional | no | `cec_u7.c3002.531000.bin`, 131072, `a255f7d0756ae67510f0bf325dc88371906df59d`, `31963b3b`, ideal |
| `apple2.ace1000_character` | 1331409.u7 | optional | no | `1331409.u7`, 4096, `e1c11495ee538f658d2918bfece8c4629f60fa13`, `744c06e1`, ideal |
| `apple2.unitron_character` | unitron.chr | optional | no | `unitron.chr`, 4096, `2f4f90d90f2f3a8c1fbea304e1072780fb22e698`, `7fdd1af6`, ideal |
| `apple2.cec_character` | cec_u13.9433c-0202.rcl-zh-32.bin | optional | no | `cec_u13.9433c-0202.rcl-zh-32.bin`, 4096, `58ad0008df72896a18601e090ee0d58155ffa5be`, `816a86f1`, ideal |
| `apple2.tk3000_character` | tk3000.f7 | optional | no | `tk3000.f7`, 8192, `a7922e2137f95271011042441d80466fba7bb828`, `70157693`, ideal |
| `apple2.franklin_character` | franklin_ace2000_videorom.bin | optional | no | `franklin_ace2000_videorom.bin`, 8192, `26ebc4b0d3080311f550090bc1b29807cb22d083`, `545bdeea`, ideal |
| `apple2.ivelultra_character` | ultra.chr | optional | no | `ultra.chr`, 4096, `479fb3f38a3f7332cef2e8c4856871afe8dc6017`, `fed62c85`, ideal |
| `apple2.unitron_keyboard` | unitron_apii+_keyboard.ic3 | optional | no | `unitron_apii+_keyboard.ic3`, 2048, `220cc21d86f1ab63a301ae7a9c5ff0f3f6cddb70`, `edc43205`, ideal |
| `apple2.ivelultra_keyboard` | ultra4.bin | optional | no | `ultra4.bin`, 2048, `676b6e775d5159049cae5b6143398ec7b2bf437a`, `3dce51ac`, ideal |
| `apple2.tk3000_keyboard` | tk3000.e13 | optional | no | `tk3000.e13`, 8192, `6a127f1458f43a00199d3dde94569b8928f05a53`, `f9b860d3`, ideal |
| `apple2.mpf3_character` | rom_video_u20_2732.bin | optional | no | `rom_video_u20_2732.bin`, 4096, `e114dcbb512ec24fb457248c1b53cbd78039ed20`, `2597bc19`, ideal |
| `apple2.mpf3_keyboard` | keyboard_u5_2732.bin | optional | no | `keyboard_u5_2732.bin`, 4096, `ada1fdad2f9503a355d798daec6b56773c802c08`, `46d4227a`, ideal |
| `apple2.character` | apple2_a2.chr | optional | no | `apple2_a2.chr`, 2048, `f9d312f128c9557d9d6ac03bfad6c3ddf83e5659`, `64f415c6`, ideal |
| `apple2.iie_character` | apple2e_342-0133-a.chr | optional | no | `apple2e_342-0133-a.chr`, 4096, `7060de104046736529c1e8a687a0dd7b84f8c51b`, `b081df66`, ideal |
| `apple2.enhanced_character` | apple2e_apple2ee_342-0265-a.chr | optional | no | `apple2e_apple2ee_342-0265-a.chr`, 4096, `b2b5d87f52693817fc747df087a4aa1ddcdb1f10`, `2651014d`, ideal |
| `apple2.iie_keyboard` | apple2e_342-0132-c.e12 | optional | no | `apple2e_342-0132-c.e12`, 2048, `12a2e718f5f4acd69b6c33a45a4a940b1440a481`, `e47045f4`, ideal |
| `apple2.enhanced_keyboard` | apple2e_apple2ee_341-0132-d.e12 | optional | no | `apple2e_apple2ee_341-0132-d.e12`, 2048, `8e14e85c645187504ec9d162b3ea614a0c421d32`, `c506efb9`, ideal |
| `apple2.programmers_aid` | apple2_341-0016-00.d0 | optional | no | `apple2_341-0016-00.d0`, 2048, `c9a81d704dc2f0c3416c20f9c4ab71fedda937ed`, `4234e88a`, ideal |
| `apple2.disk2` | a2diskii_341-0027-a.p5 | optional | no | `a2diskii_341-0027-a.p5`, 256, `d4181c9f046aafc3fb326b381baac809d9e38d16`, `ce7144f6`, ideal |
| `apple2.disk2_sequencer` | a2diskii_341-0028-a.rom | optional | no | `a2diskii_341-0028-a.rom`, 256, `e5c38009b679757b410809bc09a85008ab83212b`, `661a54d0`, ideal |
| `apple2.parallel_card` | a2pic_341-0057.7b | optional | no | `a2pic_341-0057.7b`, 512, `de8aa285dcac88b1cc80ec9128b092833f5174b6`, `0a6b084b`, ideal |
| `apple2.mouse_card` | a2mouse_341-0270-c.4b | optional | no | `a2mouse_341-0270-c.4b`, 2048, `3a9d881a8a8d30f55b9719aceebbcf717f829d6f`, `0bcd1e8e`, ideal |
| `apple2.mouse_card_mcu` | a2mouse_341-0269.2b | optional | no | `a2mouse_341-0269.2b`, 2048, `3a2baa6648efe4456d3ec3721216e57c64f7acfc`, `94067f16`, ideal |
| `apple2.videoterm` | a2vidtrm_6.ic6.bin | optional | no | `a2vidtrm_6.ic6.bin`, 2048, `19f69011ed7d2551c39d5c1cac1f5a2defc8f8fb`, `5776fa24`, ideal |
| `apple2.videoterm_50hz` | a2vidtrm_videx videoterm rom 2.4.bin | optional | no | `a2vidtrm_videx videoterm rom 2.4.bin`, 1024, `bb653836e84850ce3197f461d4e19355f738cfbf`, `bbe3bb28`, ideal |
| `apple2.videoterm_characters` | a2vidtrm_videx videoterm character rom normal.bin | optional | no | `a2vidtrm_videx videoterm character rom normal.bin`, 2048, `410b54f33d13c82e3857f1be906d93a8c5b8d321`, `87f89f08`, ideal |

## Commodore PET / CBM (`pet`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pet.basic1` | basic-1.901439-09-05-02-06.bin | **required** | no | `basic-1.901439-09-05-02-06.bin`, 8192, `3be9cd41b646fefa00d80f1c3433a06146e97c59`, `aff78300`, ideal |
| `pet.basic2` | basic-2.901465-01-02.bin | optional | no | `basic-2.901465-01-02.bin`, 8192, `9322a9f0354b9049847d98d3a045fbec860a6264`, `cf35e68b`, ideal |
| `pet.basic4` | basic-4.901465-23-20-21.bin | optional | no | `basic-4.901465-23-20-21.bin`, 12288, `d70bec479e1e3a0d0908a4897066e9959bbc11c8`, `2a940f0a`, ideal |
| `pet.kernal1` | kernal-1.901439-04-07.bin | **required** | no | `kernal-1.901439-04-07.bin`, 4096, `32dc08828e88c74d6433156e64d402b564556308`, `f0186492`, ideal |
| `pet.kernal2` | kernal-2.901465-03.bin | optional | no | `kernal-2.901465-03.bin`, 4096, `38742bdf449f629bcba6276ef24d3daeb7da6e84`, `f02238e2`, ideal |
| `pet.kernal4` | kernal-4.901465-22.bin | optional | no | `kernal-4.901465-22.bin`, 4096, `96a0fa56e0c937da92971d9c99d504e44e898806`, `cc5298a1`, ideal |
| `pet.char1` | characters-1.901447-08.bin | **required** | no | `characters-1.901447-08.bin`, 2048, `3e067cc621e4beafca2b90cb8f6dba975df2855b`, `54f32f45`, ideal |
| `pet.char2` | characters-2.901447-10.bin | optional | no | `characters-2.901447-10.bin`, 2048, `0157a2d55b7ac4eaeb38475889ebeea52e2593db`, `d8408674`, ideal |
| `pet.char8296` | characters.901640-01.bin | optional | no | `characters.901640-01.bin`, 4096, `bf346f11595a3e65e55d6aeeaa2c0cec807b66c7`, `ee8229c4`, ideal |
| `pet.edit1` | edit-1-n.901439-03.bin | **required** | no | `edit-1-n.901439-03.bin`, 2048, `f02f5fb492ba93dbbd390f24c10f7a832dec432a`, `9e1c5cea`, ideal |
| `pet.edit2g` | edit-2-n.901447-24.bin | optional | no | `edit-2-n.901447-24.bin`, 2048, `5e5502ce32f5a7e387d65efe058916282041e54b`, `e459ab32`, ideal |
| `pet.edit2b` | edit-2-b.901474-01.bin | optional | no | `edit-2-b.901474-01.bin`, 2048, `174ace3a8c0348cd21d39cc864e2adc58b0101a9`, `05db957e`, ideal |
| `pet.edit440g50` | edit-4-40-n-50Hz.901498-01.bin | optional | no | `edit-4-40-n-50Hz.901498-01.bin`, 2048, `05af284c914d53a52987b5f602466de75765f650`, `3370e359`, ideal |
| `pet.edit440g60` | edit-4-40-n-60Hz.901499-01.bin | optional | no | `edit-4-40-n-60Hz.901499-01.bin`, 2048, `8cbf086c1ce4dfb2a2fe24c47476dfb878493dee`, `5f85bdf8`, ideal |
| `pet.edit440b50` | edit-4-40-b-50Hz.ts.bin | optional | no | `edit-4-40-b-50Hz.ts.bin`, 2048, `9f91fbabfdd532d003d2508f399574ba8ec6ee5f`, `16fb070c`, ideal |
| `pet.edit440b60` | edit-4-40-b-60Hz.ts.bin | optional | no | `edit-4-40-b-60Hz.ts.bin`, 2048, `f672bb7155c9a90f1d40ff442b8883b2620d0623`, `7a0e59ad`, ideal |
| `pet.edit480b50` | edit-4-80-b-50Hz.901474-04.bin | optional | no | `edit-4-80-b-50Hz.901474-04.bin`, 2048, `66887061b6c4ebef7d6efb90af9afd5e2c3b08ba`, `abb000e7`, ideal |
| `pet.edit480b60` | edit-4-80-b-60Hz.901474-03.bin | optional | no | `edit-4-80-b-60Hz.901474-03.bin`, 2048, `c605fa343fd77c73cbe1e0e9567e2f014f6e7e30`, `5674dd5e`, ideal |
| `pet.edit8296` | edit-8296.ue8 | optional | no | `edit-8296.ue8`, 2048, `b715db83fd26458dfd254bef5c4aae636753f7f5`, `a3475de6`, ideal |
| `pet.edit8296ed` | edit-8296-execudesk.ue8 | optional | no | `edit-8296-execudesk.ue8`, 4096, `7ea63a2d651f516e96b8725195c13542ea495ebd`, `bef0eaa1`, ideal |
| `pet.oracle` | oracle-3.03.ue10 | optional | no | `oracle-3.03.ue10`, 4096, `f876933087c9633b0fafff4d1dc198017f250267`, `1ee9485d`, ideal |
| `pet.paperclip` | paperclip-2.84.ue9 | optional | no | `paperclip-2.84.ue9`, 4096, `1c0f883cd3b8ded42ec00d83f7e7f0887f91fec0`, `8fb11d4b`, ideal |
| `pet.waterloo_a` | superpet-901898-01.u17 | optional | no | `superpet-901898-01.u17`, 4096, `0414b3ab847c8977eb05c2fcc72efcf2f9d92871`, `728a998b`, ideal |
| `pet.waterloo_b` | superpet-901898-02.u18 | optional | no | `superpet-901898-02.u18`, 4096, `df154939b934d0aeeb376813ec1ba0d43c2a3378`, `6beb7c62`, ideal |
| `pet.waterloo_c` | superpet-901898-03.u19 | optional | no | `superpet-901898-03.u19`, 4096, `6c5b0cce97068f8841112ba6d5cd8e568b562fa3`, `5db4983d`, ideal |
| `pet.waterloo_d` | superpet-901898-04.u20 | optional | no | `superpet-901898-04.u20`, 4096, `b42a2050a319a1ffca7868a8d8d635fadd37ec37`, `f55fc559`, ideal |
| `pet.waterloo_e` | superpet-901897-01.u21 | optional | no | `superpet-901897-01.u21`, 2048, `e8ce8347451a001214a5e71a13081b38b4be23bc`, `b2cee903`, ideal |
| `pet.waterloo_f` | superpet-901898-05.u22 | optional | no | `superpet-901898-05.u22`, 4096, `9b4a5134d20345171e7303445f87c4e0b9addc96`, `f42df0cb`, ideal |
| `pet.edit4bnocrtc` | edit-4-b-noCRTC.901474-02.bin | optional | no | `edit-4-b-noCRTC.901474-02.bin`, 2048, `0ca5c4e8f532f914cb0bf86ea9900f20f0a655ce`, `75ff4af7`, ideal |
| `pet.dos2031` | dos2031-901484-03+05.bin | optional | no | `dos2031-901484-03+05.bin`, 16384, `c53e180a96649ceb3f421739e8dc66faba7cba44`, `21b80fdf`, ideal |
| `pet.dos2040` | dos2040-901468-06+07.bin | optional | no | `dos2040-901468-06+07.bin`, 8192, `e37b3bfd801eb19dea50cf8b4a6af8613c3520d3`, `d04c1fbb`, ideal |
| `pet.dos3040` | dos3040-901468-11-13.bin | optional | no | `dos3040-901468-11-13.bin`, 12288, `02bd4b0c8508b3874b95799a9a63caf369c837de`, `f4967a7f`, ideal |
| `pet.fdc4040` | fdc4040-901466-04.uk3 | optional | no | `fdc4040-901466-04.uk3`, 1024, `6645fa40b81be1ff7d1384e9b52df06a26ab0bfb`, `0ab338dc`, ideal |
| `pet.fdc8050` | fdc8050-901869-01.uk3 | optional | no | `fdc8050-901869-01.uk3`, 1024, `3a9a80f72ce76e5f5c72513f8ef7553212912ae3`, `2915327a`, ideal |
| `pet.dos4040` | dos4040-901468-14-16.bin | optional | no | `dos4040-901468-14-16.bin`, 12288, `245abbe76581558d270cdbb6fe55f56748403d8e`, `40e0ebaa`, ideal |
| `pet.dos8050_8250` | dos1001-901887+8-01.bin | optional | no | `dos1001-901887+8-01.bin`, 16384, `d50b093828888146596f17ae0df9ef3dfde71b05`, `87e6a94e`, ideal |
| `pet.char_de` | chargen.de | optional | no | `chargen.de`, 2048, `a4f0df13473d7f9cd31fd62cfcab11318e2fb1dc`, `3bb8cb87`, ideal |
| `pet.edit480b50alt` | edit-4-80-b-50Hz.901474-04_.bin | optional | no | `edit-4-80-b-50Hz.901474-04_.bin`, 2048, `81975eab31a8f4f51ae2a20d099a567c7b3f2dd1`, `845a44e6`, ideal |

## Commodore 128 (`c128`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `c128.kernal` | International KERNAL, editor and Z80 boot ROM | **required** | no | `318020-05`, 16384, `ceb6e1a1bf7e08eb9cbc651afa29e26adccf38ab`, `ba456b8e`, ideal<br>`315078-03`, 16384, `3629b3fa28b6a30bcc027b647f26654929ed1b0f`, `bff7550b`, acceptable |
| `c128.basiclo` | BASIC 7.0 low ROM | **required** | no | `318018-04`, 16384, `d53a7884404f7d18ebd60dd3080c8f8d71067441`, `9f9c355b`, ideal |
| `c128.basichi` | BASIC 7.0 high ROM | **required** | no | `318019-04`, 16384, `c4fb4a714e48a7bf6c28659de0302183a0e0d6c0`, `6e2c91a7`, ideal |
| `c128.chargen` | International character generator | **required** | no | `390059-01`, 8192, `29ed066d513f2d5c09ff26d9166ba23c2afb2b3f`, `6aaaafe6`, ideal |
| `c128.kernal.de` | German KERNAL | optional | no | `325172-01`, 16384, `98c34e0dec9f52d7862b56bb287d2573eb3f6364`, `d311dab1`, ideal |
| `c128.chargen.de` | German character generator | optional | no | `325173-01D`, 8192, `70eccd8b944146f6b60f1519b830a4ee8928d4fa`, `c8def186`, ideal<br>`315079-01`, 8192, `638f8aff51c2ac4f99a55b12c4f8c985ef4bebd3`, `fe5a2db1`, acceptable |
| `c128.kernal.fi` | Swedish/Finnish KERNAL | optional | no | `kernalfi`, 16384, `d08e7991a6df14a843e92daafaf6756337959ba4`, `d3ecea84`, ideal |
| `c128.chargen.fi` | Swedish/Finnish character generator | optional | no | `325181-01`, 8192, `aca3f7321ee7e6152f1f0afad646ae41964de4fb`, `7a70d9b8`, ideal |
| `c128.kernal.fr` | French KERNAL | optional | no | `kernalfr`, 16384, `a0680d04db3232fa9f58598e5c9f09c4fe94f601`, `2df282b8`, ideal |
| `c128.chargen.fr` | French character generator | optional | no | `325167-02`, 8192, `9119b27a1bf885fa4c76fff5d858c74c194dd2b8`, `bad36b88`, ideal |
| `c128.kernal.it` | Italian KERNAL | optional | no | `kernalit`, 16384, `592a626eb2b5372596ac374d3505c3ce78dd040f`, `74d6b084`, ideal |
| `c128.chargen.it` | Italian character generator | optional | no | `325167-02`, 8192, `9119b27a1bf885fa4c76fff5d858c74c194dd2b8`, `bad36b88`, ideal |
| `c128.kernal.no` | Norwegian KERNAL | optional | no | `kernalno`, 16384, `00fe2fd610a812121befab1e7238fa882c0f8257`, `a5406848`, ideal |
| `c128.chargen.no` | Norwegian character generator | optional | no | `325078-02`, 8192, `5a87faa457979e7b6f434251a9e32f4483b337b3`, `ba95c625`, ideal |
| `c128.basic64` | BASIC V2 ROM for C64 mode | **required** | no | `901226-01`, 8192, `79015323128650c742a3694c9429aa91f355905e`, `f833d117`, ideal |
| `c128.kernal64` | C64 mode KERNAL | **required** | no | `901227-03`, 8192, `1d503e56df85a62fee696e7618dc5b4e781df1bb`, `dbe3e7c7`, ideal |
| `c128.kernal64.no` | Norwegian C64 mode KERNAL | optional | no | `325179-01`, 8192, `b4862cac7b9319d8e912887c97fc270d4c239349`, `dd2976d2`, ideal |
| `c128.kernal64.fi` | Swedish/Finnish C64 mode KERNAL | optional | no | `325182-01`, 8192, `e4f52d9b36c030eb94524eb49f6f0774c1d02e5e`, `f10c2c25`, ideal |
| `c128.1571` | 1571 DOS ROM | optional | no | `310654-05`, 32768, `f1be619c106641a685f6609e4d43d6fc9eac1e70`, `5755bae3`, ideal |
| `c128.1541ii` | 1541-II DOS ROM | optional | no | `251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `c128.1541.c000` | 1541 DOS ROM ($C000) | optional | no | `325302-01`, 8192, `8e0547430135ba462525c224e76356bd3d430f11`, `29ae9752`, ideal |
| `c128.1541.e000` | 1541 DOS ROM ($E000) | optional | no | `901229-05`, 8192, `f5d60777440829e46dc91285e662ba072acd2d8b`, `361c9f37`, ideal |

## Acorn Atom (`atom`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atom.abasic` | Atom BASIC and kernel (IC20) | **required** | no | `BASIC and kernel`, 8192, `0072c83458a9690a3ea1f6094f0f38cf8e96a445`, `289b7791`, ideal |
| `atom.afloat` | Atom floating-point ROM (IC21) | optional | no | `Floating point`, 4096, `ebcde5b36cb3a3344567cbba4c7b9fde015f4802`, `81d86af7`, ideal |
| `atom.dosrom` | Atom DOS ROM (U15) | optional | no | `DOS`, 4096, `71ea0a4b8d9c3caf9718fc7cc279f4306a23b39c`, `c431a9b7`, ideal |

## Enterprise 64/128 (`enterprise`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `enterprise.exos20` | Enterprise 64 EXOS 2.0 (32K) | **required** | no | `ep64_9256ds-0038_enter05-23-a.u2`, 32768, `6033a0535136c40c47137e4d1cd9273c06d5fdff`, `d421795f`, ideal |
| `enterprise.exos21` | Enterprise 128 EXOS 2.1 (32K) | **required** | no | `ep64_ep128_9256ds-0019_enter08-45-a.u2`, 32768, `55315b20fecb4441a07ee4bc5dc7153f396e0a2e`, `982a3b44`, ideal |
| `enterprise.basic` | BASIC cartridge (16K) | optional | no | `BASIC Interpreter v2.1 (Intelligent Software)`, 16384, `03bbb386cf530e804363acdfc1d13e64cf28af2e`, `55f96251`, ideal |
| `enterprise.exdos13` | EXDOS 1.3 ROM for the WD1770 interface (32K) | optional | no | `Disk Controller v1.3 (Intelligent Software)`, 32768, `31c8be089526aa8aa019c380cdf51ddd3ee76454`, `d1d7e157`, ideal |
| `enterprise.exdos` | EX-DOS ROM for the WD1770 interface (16K) | optional | no | `EX-DOS EPROM (Enterprise)`, 16384, `05ba161aa8796c04f227eb2d52496943ada814f2`, `e6daa0e9`, ideal |

## Amstrad PCW (`pcw`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pcw.keyboard` | PCW keyboard controller (8048, 40027, IC801) | **required** | no | `40027.ic801`, 1024, `210e7e25228c79d2920679f217d68e4f14055825`, `25260958`, ideal |
| `pcw.printer` | PCW8256/8512/9256 printer controller (8041, 40026, IC701; holds the boot program) | optional | no | `40026.ic701`, 1024, `91679cc5e07464ac55ef9a10f7095b2438223332`, `ee8890ae`, ideal |
| `pcw.printer9512` | PCW9512 printer controller (40103, IC109; holds the boot program) | optional | no | `40103.ic109`, 8192, `ebbf0ef19d39912c1c127c748514dd299915f88b`, `a64d450a`, ideal |

## Spectravideo SVI (`svi`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `svi.bios111` | SV extended BASIC version 1.11 (the BIOS and BASIC, 32K) | optional | no | `svi111.rom`, 32768, `10349ce675f6d6d47f0976e39cb7188eba858d89`, `bc433df6`, ideal |
| `svi.bios110` | SV extended BASIC version 1.1 (the BIOS and BASIC, 32K) | optional | no | `svi110.rom`, 32768, `7d8daf52f78371ca2c9443e04827c8e1f98c8f2c`, `709904e9`, ideal |
| `svi.bios100` | SV extended BASIC version 1.0 (the BIOS and BASIC, 32K) | optional | no | `svi100.rom`, 32768, `07758272df475e5e06187aa3574241df1b14035b`, `98d48655`, ideal |
| `svi.sv806` | SV-806 80-column card character ROM (4K, English) | optional | no | `sv806.ic27`, 4096, `ed45cb0e9bd18a9d7bd74f87e620f016a7ae840f`, `850bc232`, ideal |
| `svi.sv806se` | SV-806 80-column card character ROM (4K, Swedish) | optional | no | `sv806se.ic27`, 4096, `3f16d5513ad35692488ae7d864f660e76c6e8ed3`, `daea8956`, ideal |

## Exidy Sorcerer (`sorcerer`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sorcerer.exmo1_1` | Sorcerer monitor ROM, first half (&E000-&E7FF) | **required** | no | `EXMO1 1.1e (exmo1-1.1e)`, 2048, `72fcad6dd1ed5ec0527f967604401284d0e4b6a1`, `ac924f67`, ideal |
| `sorcerer.exmo1_2` | Sorcerer monitor ROM, second half (&E800-&EFFF) | **required** | no | `EXMO1 2.2e (exmo1-2.2e)`, 2048, `c68bed7344091bca135e427b4793cc7d49ca01be`, `ead1d0f6`, ideal |
| `sorcerer.exchr1` | Sorcerer character ROM (128 characters, &F800-&FBFF) | **required** | no | `EXCHR-1.20d`, 1024, `2bf07a59c506b6e0c01ec721fb7b747b20f5dced`, `4a7e1cdd`, ideal |
| `sorcerer.exm011_1` | Sorcerer II monitor ROM, first half (&E000-&E7FF) | optional | no | `EXM011 1.1e (exm011-1.1e)`, 2048, `d7e0ada64d72d33e0790690be86a36020b41fd0d`, `af9394dc`, ideal |
| `sorcerer.exm011_2` | Sorcerer II monitor ROM, second half (&E800-&EFFF) | optional | no | `EXM011 2.2e (exm011-2.2e)`, 2048, `b94127bfe99e5dc1cf5dbbb7d1b099b0ca036cd0`, `49978d6c`, ideal |
| `sorcerer.exmon12_1` | EXMON 1.2 monitor ROM, first half (&E000-&E7FF) | optional | no | `EXMON 1.2 ex1-2.1e (CRC 7f915d7b)`, 2048, `9b8cd779019bd736595af888dc86b1ec0e7066c2`, `7f915d7b`, ideal |
| `sorcerer.exmon12_2` | EXMON 1.2 monitor ROM, second half (&E800-&EFFF) | optional | no | `EXMON 1.2 ex1-2.2e (CRC dc859453)`, 2048, `c3130a34365a1a7c5ef63188ade90a17780d7b0a`, `dc859453`, ideal |
| `sorcerer.dwmon22a_1` | DWMON 2.2A monitor ROM, first half (&E000-&E7FF) | optional | no | `DWMON 2.2A dwmon22a.1e (CRC 82f78769)`, 2048, `6b999738c160557452fc25cbbe9339cfe651768b`, `82f78769`, ideal |
| `sorcerer.dwmon22a_2` | DWMON 2.2A monitor ROM, second half (&E800-&EFFF) | optional | no | `DWMON 2.2A dwmon22a.2e (CRC 6239871b)`, 2048, `e687bc9669c310a3d2debb87f79d168017f35f34`, `6239871b`, ideal |
| `sorcerer.dwmon22c_1` | DWMON 2.2C monitor ROM, first half (&E000-&E7FF) | optional | no | `DWMON 2.2C dwmon22c.1e (CRC a22db498)`, 2048, `ebedbce7454007f5a02fafe449fd09169173d7b3`, `a22db498`, ideal |
| `sorcerer.dwmon22c_2` | DWMON 2.2C monitor ROM, second half (&E800-&EFFF) | optional | no | `DWMON 2.2C dwmon22c.2e (CRC 7b22b65a)`, 2048, `7f23dd308f34b6d795d6df06f2387dfd17f69edd`, `7b22b65a`, ideal |
| `sorcerer.ddmon13_1` | DDMON 1.3 monitor ROM, first half (&E000-&E7FF) | optional | no | `DDMON 1.3 ddmon.1e (CRC 6ce481da)`, 2048, `c927762b29a281b7c13d59bb17ea56494c64569b`, `6ce481da`, ideal |
| `sorcerer.ddmon13_2` | DDMON 1.3 monitor ROM, second half (&E800-&EFFF) | optional | no | `DDMON 1.3 ddmon.2e (CRC 50069b13)`, 2048, `0808018830fac15cceaed8ff2b19900f77447470`, `50069b13`, ideal |
| `sorcerer.adsmon_1` | ADSMON monitor ROM, first half (&E000-&E7FF) | optional | no | `ADSMON adsmon.1e (CRC 460f981a)`, 2048, `bdae1d87b9e8ae2cae11663acd349b9ed2387094`, `460f981a`, ideal |
| `sorcerer.adsmon_2` | ADSMON monitor ROM, second half (&E800-&EFFF) | optional | no | `ADSMON adsmon.2e (CRC cb3f1dda)`, 2048, `3fc14306e83d73b9b9afd9b543566e52ba3e008f`, `cb3f1dda`, ideal |
| `sorcerer.tvimonc15_1` | TVI-MON C V1.5 monitor ROM, first half (&E000-&E7FF) | optional | no | `TVI-MON C V1.5 tvc-1.1e (CRC efc15a18)`, 2048, `3dee821270a0d83453b18baed88a024dfd0d7a6c`, `efc15a18`, ideal |
| `sorcerer.tvimonc15_2` | TVI-MON C V1.5 monitor ROM, second half (&E800-&EFFF) | optional | no | `TVI-MON C V1.5 tvc-2.2e (CRC bc194487)`, 2048, `dcfd916558e3e3be22091c5558ea633c332cf6c7`, `bc194487`, ideal |
| `sorcerer.esag13b_right` | ESAG 1.3/B monitor ROM, first half (&E000-&E7FF) | optional | no | `ESAG 1.3/B right.1e (CRC 95586fea)`, 4096, `9263b0c5f059b70799e0704aa18437b04487e1b0`, `95586fea`, ideal |
| `sorcerer.esag13b_left` | ESAG 1.3/B monitor ROM, second half (&E800-&EFFF) | optional | no | `ESAG 1.3/B left.2e (CRC 153d1628)`, 4096, `e9421e8eeaa5945d0e1e5135058bfe9796db8458`, `153d1628`, ideal |
| `sorcerer.smn65813c_1` | Standard Monitor 658 ver 1.3/C, first half (&E000-&E7FF) | optional | no | `SM658 13c.1e (CRC c3c56505)`, 2048, `6b88f9911b897825b10f8184ddf27af5d8cbdc4d`, `c3c56505`, ideal |
| `sorcerer.smn65813c_2` | Standard Monitor 658 ver 1.3/C, second half (&E800-&EFFF) | optional | no | `SM658 13c.2e (CRC e1ac92a8)`, 2048, `302096c500cc87f0441f000a01b5ddfa3c102662`, `e1ac92a8`, ideal |
| `sorcerer.diskboot` | Sorcerer Micropolis disk boot ROM (&BC00-&BCFF) | optional | no | `DiskBoot (1979)(Exidy Inc.)`, 256, `cd1ef5fb0312cd1640e0853d2442d7d858bc3e3b`, `d82a40d6`, ideal |
| `sorcerer.videodisk` | Sorcerer video/disk unit boot ROM (&BF00-&BFFF) | optional | no | `boot.bin (video/disk unit)`, 256, `99678e3cc4f315a0cf7d52aae511e405dc314190`, `352e36bc`, ideal |
| `sorcerer.basic` | Standard BASIC ROM-PAC (8K), put in for a BASIC tape that is started | optional | no | `exidy standard basic v1.rom`, 8192, `d9e6d50b97b6777720ca32c31760ed3d62dbe3fd`, `3468d561`, ideal |

## TRS-80 (`trs80`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `trs80.level1` | TRS-80 Model I Level I BASIC ROM (4K) | optional | no | `trs80_level1.rom`, 4096, `20d75478fbf42214381e05b14f57072f3970f765`, `70d06dff`, ideal |
| `trs80.l2a` | TRS-80 Model I Level II BASIC ROM A (4K, Z1) | optional | no | `trs80l2_rom-a.z1`, 4096, `e8f8f6a4460a6f6755873580be6ff70cebe14969`, `37c59db2`, ideal<br>`trs80l2_rom-a_alt.z1 (R/S L2)`, 4096, `0e63fc11e207bfd5288118be5d263e7428cc128b`, `be46faf5`, acceptable |
| `trs80.l2b` | TRS-80 Model I Level II BASIC ROM B (4K, Z2) | optional | no | `trs80l2_rom-b.z2`, 4096, `43c538ca77623af6417474ca5b95fb94205500c1`, `05818718`, ideal<br>`trs80l2_rom-b_alt.z2 (R/S L2)`, 4096, `2a38e0a248f6619d38f1a108eea7b95761cf2aee`, `6c791c2d`, acceptable |
| `trs80.l2c` | TRS-80 Model I Level II BASIC ROM C (4K, Z3) | optional | no | `trs80l2_rom-c.z3`, 4096, `1e1abcfb5b02d4567cf6a81ffc35318723442369`, `306e5d66`, ideal<br>`trs80l2_rom-c_alt.z3 (R/S L2)`, 4096, `6279f6a68f927ea8628458b278616736f0b3c339`, `55b3ad13`, acceptable |
| `trs80.chargen` | TRS-80 Model I character generator (1K, MCM6670P Z29) | optional | no | `trs80l2_mcm6670p.z29`, 1024, `0d2cd4197d54e2e872b515bbfdaa98efe502eda7`, `0033f2b9`, ideal |
| `trs80.m3a` | TRS-80 Model III Level II BASIC ROM A (8K, U104) | optional | no | `trs80m3_8041364.u104`, 8192, `257cea6b9b46912d4681251019ec2b84f1b95fc8`, `ec0c6daa`, ideal |
| `trs80.m3b` | TRS-80 Model III Level II BASIC ROM B (4K, U105) | optional | no | `trs80m3_8040332.u105`, 4096, `ec0a19d4b72f71e51965de63250009c3c4e4cab3`, `ed4ee921`, ideal |
| `trs80.m3c` | TRS-80 Model III Level II BASIC ROM C (2K, U106) | optional | no | `trs80m3_8040316c.u106 (rev C)`, 2048, `6f395bba822d39d3cd2b73c8ea25aab4c4c26da7`, `c8f79433`, ideal<br>`trs80m3_8040316b.u106 (rev B)`, 2048, `297dca756a9d3c6fd13e0fa6f93d172ff795b520`, `84a5702d`, acceptable<br>`trs80m3_276a.u106 (Network III v2)`, 2048, `bef621e5ae2a8c1f9e7f6325b7841f5ab8ab7e6a`, `7d38720a`, acceptable |
| `trs80.m3chargen` | TRS-80 Model III character generator (2K, U36) | optional | no | `trs80m3_8044316a.u36`, 2048, `c52ee41439bd5e57c3b113ebfd61c951e2af4446`, `444c8b60`, ideal |
| `trs80.m3l1` | TRS-80 Model III Level I BASIC ROM (4K, U104) | optional | no | `trs80m3_8040032.u104`, 4096, `f823ab6ceb102588d27e5f5c751e31175289291c`, `6418d641`, ideal |
| `trs80.m4` | TRS-80 Model 4 BASIC ROMs (14K, U68, U69 and U70) | optional | no | `trs80m4.rom`, 14336, `752555fdd0ff23abc9f35c6e03d9d9b4c0e9677b`, `1a92d54d`, acceptable |
| `trs80.m4pboot` | TRS-80 Model 4P boot ROM (4K, U69) | optional | no | `trs80m4p_8075332.u69`, 4096, `6393396eaa10a84b9e9f0cf5930aba73defc5c52`, `3a738aa9`, ideal |
| `trs80.m4pchargen` | TRS-80 Model 4P character generator (2K, U103) | optional | no | `trs80m4p_8049007.u103`, 2048, `c9426ab2b2aa5380dc97a7b9c048ccd1bbde92ca`, `1ac44bea`, ideal |
| `trs80.genie_a` | Video Genie BASIC ROM A (4K, Z10) | optional | no | `eg3003 3001.z10`, 4096, `d8c052be5a2d0ec74433043684791d0554bf203b`, `8f5214de`, ideal |
| `trs80.genie_b` | Video Genie BASIC ROM B (4K, Z11) | optional | no | `eg3003 3002.z11`, 4096, `a3ca32757f269e09316e1e91ba1502774e2f5155`, `46e88fbf`, ideal |
| `trs80.genie_ext` | Genie I and II extension ROM (2K, Z13) | optional | no | `sys80.z13`, 2048, `dad21ec60973eb66e499fe0ecbd469118826a715`, `2a851e33`, ideal<br>`tcs-ext.z13 (TCS, Germany)`, 2048, `be0c2a5fb9cb01173c4da6dc8c71ca5975f441bb`, `8f2ac112`, acceptable |
| `trs80.genie3` | Genie III boot ROM (2K) | optional | no | `5100-01.bin`, 2048, `5a6ad3e0a80b8c5eee7b235f6ecaba07bfca8267`, `ef4fbd20`, ideal |
| `trs80.genie3_chargen` | Genie III character generator (2K, German) | optional | no | `genie3de_cg.bin`, 2048, `60071dea1177202fa727dc12c828fe097f0c7952`, `74aeca3b`, ideal |
| `trs80.ht1080z_chargen` | HT-1080Z Series I character generator (2K, Z25) | optional | no | `ht1080z.z25`, 2048, `a15f30a543e53d3e30927a2e5b766fcf80f0ae31`, `e8c59d4f`, ideal |
| `trs80.ht1080z2_ext` | HT-1080Z Series II extension ROM (2K, Z13) | optional | no | `ht1080z2.z13`, 2048, `b08746b187946e78c4971295c0aefc4e3de97115`, `07415ac6`, ideal |
| `trs80.ht1080z2_chargen` | HT-1080Z Series II character generator (2K, Z25) | optional | no | `ht1080z2.z25`, 2048, `1ba949f8596f1976546f99a3fdcd3beb7aded2c5`, `6728f0ab`, ideal |
| `trs80.lnw_a` | LNW80 BASIC ROM A (2K, U78) | optional | no | `lnw_a.u78`, 2048, `cd28e72efcfebde6cf1c7dbec4a4880a69e683da`, `e09f7e91`, ideal |
| `trs80.lnw_a1` | LNW80 BASIC ROM A1 (2K, U75) | optional | no | `lnw_a1.u75`, 2048, `ccf31d3f9d02c3b68a0ee3be4984424df0e83ab0`, `ac297d99`, ideal |
| `trs80.lnw_b` | LNW80 BASIC ROM B (2K, U79) | optional | no | `lnw_b.u79`, 2048, `13e3d81c6f0de0e93956fa58c465b5368ea51682`, `c4303568`, ideal |
| `trs80.lnw_b1` | LNW80 BASIC ROM B1 (2K, U76) | optional | no | `lnw_b1.u76`, 2048, `8c489670977892d7f2bfb098f5df0b4dfa8fbba6`, `3a5ea239`, ideal |
| `trs80.lnw_c` | LNW80 BASIC ROM C (2K, U80) | optional | no | `lnw_c.u80`, 2048, `232efbe23c3f5c2c6655466ebc0a51cf3697be9b`, `2ba025d7`, ideal |
| `trs80.lnw_c1` | LNW80 BASIC ROM C1 (2K, U77) | optional | no | `lnw_c1.u77`, 2048, `20102de89a3ee4a65366bc2d62be94da984a156b`, `ed547445`, ideal |
| `trs80.lnw_chargen` | LNW80 character generator (2K, U100) | optional | no | `lnw_chr.u100`, 2048, `be2a009a07e4378d070002a558705e9a0de59389`, `c89b27df`, ideal |
| `trs80.aster` | Aster CT-80 BASIC and boot ROMs (14K) | optional | no | `aster.rom`, 14336, `4d0a45d5a282b9f29aef8ecb3cdf6d1ca3c8cffd`, `cced8514`, ideal |
| `trs80.aster_chargen` | Aster CT-80 character generator (8K) | optional | no | `aster_chargen.bin`, 8192, `d3b36e232c529b95038d5ff3690a52045ba519e8`, `b55020fb`, ideal |
| `trs80.max80` | Lobo MAX-80 boot ROM (512 bytes, E12) | optional | no | `max80.e12`, 512, `78663711c6100a67ef18382284565feda2bbbf77`, `cf316f25`, ideal |
| `trs80.cp500` | Prologica CP-500 BASIC and monitor ROM (16K, CI111) | optional | no | `s_8407_cn62516n_cp500a_prologica_83.ci111`, 16384, `0eb07baee80f1ee1f28a609eb63a9245dcb68adb`, `c2fc1b92`, ideal |
| `trs80.cp500_chargen` | Prologica CP-500 character generator (2K, CI36) | optional | no | `100.105.ci36`, 2048, `49176ceea6cc003efa04fad2f31829b9432fe10f`, `1765931e`, ideal |
| `trs80.meritum_0` | Meritum I BASIC ROM 0 (2K, IC7) | optional | no | `meritum rom_0.ic7`, 2048, `e91cedfe2ce7636d37d5b765e5bbc8168deaba77`, `1ecf7205`, ideal |
| `trs80.meritum_1` | Meritum BASIC ROM 1 (2K, IC8) | optional | no | `meritum rom_1.ic8`, 2048, `ccf31d3f9d02c3b68a0ee3be4984424df0e83ab0`, `ac297d99`, ideal |
| `trs80.meritum_2` | Meritum BASIC ROM 2 (2K, IC9) | optional | no | `meritum rom_2.ic9`, 2048, `6dfdf3806ed2b6502e09a1b6922f21494134cc05`, `a21d0d62`, ideal |
| `trs80.meritum_3` | Meritum I BASIC ROM 3 (2K, IC10) | optional | no | `meritum rom_3.ic10`, 2048, `8c489670977892d7f2bfb098f5df0b4dfa8fbba6`, `3a5ea239`, ideal |
| `trs80.meritum_4` | Meritum I BASIC ROM 4 (2K, IC11) | optional | no | `meritum rom_4.ic11`, 2048, `232efbe23c3f5c2c6655466ebc0a51cf3697be9b`, `2ba025d7`, ideal |
| `trs80.meritum_5` | Meritum BASIC ROM 5 (2K, IC12) | optional | no | `meritum rom_5.ic12`, 2048, `20102de89a3ee4a65366bc2d62be94da984a156b`, `ed547445`, ideal |
| `trs80.meritum_6` | Meritum I extension ROM (2K, IC13) | optional | no | `meritum rom_6.ic13`, 2048, `05f67fed3c3f69ad210823460bacf40166cbf06e`, `650c0f47`, ideal |
| `trs80.meritum_chargen` | Meritum I character generator (2K, IC72) | optional | no | `meritum char_gen.ic72`, 2048, `1274d14efad46e5397bd9952e1277ebee44e0491`, `626fb8b1`, ideal |
| `trs80.meritum2_0` | Meritum II BASIC ROM 0 (2K, IC7) | optional | no | `meritum2 01.ic7`, 2048, `dae8b14eb2ddb2a8b4458215180ebc0fb781816a`, `ed705a47`, ideal |
| `trs80.meritum2_3` | Meritum II BASIC ROM 3 (2K, IC10) | optional | no | `meritum2 04.ic10`, 2048, `602f0ba1e1267f24620f993acac019ac6342a594`, `3610bdda`, ideal |
| `trs80.meritum2_4` | Meritum II BASIC ROM 4 (2K, IC11) | optional | no | `meritum2 05.ic11`, 2048, `bd19187dd992168af43bd68055343d515f152624`, `461fbf0d`, ideal |
| `trs80.meritum2_6` | Meritum II disk ROM (2K, IC13) | optional | no | `meritum2 07.ic13`, 2048, `faace7353ffbef6587b1b9e7f8b312e0892e3427`, `044b1459`, ideal |
| `trs80.meritum2_chargen` | Meritum II character generator (4K, IC72) | optional | no | `meritum2 chargen.ic72`, 4096, `6e45a27f68c3491c403b4eafe45a108f348dd2fd`, `3dfc6439`, ideal |

## Colour Genie EG2000 (`cgenie`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cgenie.rom1` | Colour Genie BASIC ROM 1 (4K, &0000: Z1) | optional | no | `cgenie_cg_rom1.z1`, 4096, `fe7f06f8e2b648d695d4787d00a374d3e4ac5d39`, `d3369420`, ideal |
| `cgenie.rom2` | Colour Genie BASIC ROM 2 (4K, &1000: Z2) | optional | no | `cgenie_cg_rom2.z2`, 4096, `343d595b4eeaea627f9c36d5cef3827c79593425`, `73d2c9ea`, ideal |
| `cgenie.rom3` | Colour Genie BASIC ROM 3 (4K, &2000: Z3) | optional | no | `cgenie_cg_rom3.z3`, 4096, `6ba151759fd8fd367806cf2dd5f1dfc33ee9521f`, `3f358811`, ideal |
| `cgenie.rom4` | Colour Genie BASIC ROM 4 (4K, &3000: Z4) | optional | no | `cgenie_cg_rom4.z4`, 4096, `d7d61208a9855ffd09ecb051618f5ed6a8816f3f`, `be235782`, ideal |
| `cgenie.font` | Colour Genie character ROM (2K) | optional | no | `cgenie_cgenie1.fnt`, 2048, `d53df8212b521892cc56be690db0bb474627d2ff`, `4fed774a`, ideal<br>`cgenie_cgenieg.fnt (German umlauts)`, 2048, `fb96f608fdb47391145fdcd614a9c7a79756e6a4`, `c3e60d57`, acceptable |
| `cgenienz.rom1` | Colour Genie New Zealand BASIC version 1 (16K) | optional | no | `cgenienz_cg-basic-rom-v1-pal-en.rom`, 16384, `b7f984bc5cd979c7ad11ff909e8134f694aea7aa`, `844aaedd`, ideal |
| `cgenienz.rom2` | Colour Genie New Zealand BASIC version 2 (16K) | optional | no | `cgenienz_cgromv2.rom`, 16384, `e199e4429bab6f9fca2bb05e71324538928a693a`, `cfb84e09`, ideal |
| `cgenie.fdc` | Colour Genie EG2013 disk controller DOS ROM (8K, &C000) | optional | no | `cgenie_fdc_cgdos.rom`, 8192, `6dcac110f87897e1ee7521aefbb3d77a14815893`, `2a96cf74`, ideal<br>`cgenie_fdc_cgdos-v2.rom (version 2)`, 8192, `513fef9fea81bee8f5edcf831095e90941e7cd69`, `9dace9c1`, acceptable |

## TI-99/4A (`ti99`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ti99.high` | TI-99/4A Console ROM high byte | **required** | no | `Console ROM high byte`, 4096, `a45245707c3dccea902b718554a882d214a82504`, `ee859c5f`, ideal |
| `ti99.low` | TI-99/4A Console ROM low byte | **required** | no | `Console ROM low byte`, 4096, `f4e774fd5913b387a763f1b8de5524c54b255434`, `37859301`, ideal |
| `ti99.grom0` | TI-99/4A GPL monitor | **required** | no | `GPL monitor`, 6144, `ea15d8b0ac52112dc0d5f4ab9a79ac8ca1cc1bbc`, `2445a5e8`, ideal |
| `ti99.grom1` | TI-99/4A TI BASIC first GROM | **required** | no | `TI BASIC first GROM`, 6144, `3ecead4b83ec525084c70b6123d4053f8a80e1f7`, `b8f367ab`, ideal |
| `ti99.grom2` | TI-99/4A TI BASIC second GROM | **required** | no | `TI BASIC second GROM`, 6144, `e255f0d65d69b927cecb8fcfac7a4c17d585ea96`, `e0bb5341`, ideal |
| `ti99.eu` | TI-99/4A European TI BASIC first GROM | optional | no | `European TI BASIC first GROM`, 6144, `1a98de5ee886dce705de5cce11034a7be31aceac`, `6885326d`, ideal |
| `ti99.qi` | TI-99/4A QI GPL monitor | optional | no | `QI GPL monitor`, 6144, `95dcf5b7350ade65297eadd2d680c27561cc975c`, `8b07772d`, ideal |
| `ti99.4high` | TI-99/4 Console ROM high byte | optional | no | `994_rom_hb.u610`, 4096, `d085213c64701d429ae535f9a4ac8a50427a8343`, `6fcf4b15`, ideal |
| `ti99.4low` | TI-99/4 Console ROM low byte | optional | no | `994_rom_lb.u611`, 4096, `7741ae9294c51a44a78033d1b77c01568a6bbfb9`, `491c21d1`, ideal |
| `ti99.4grom0` | TI-99/4 GPL monitor | optional | no | `994_grom0.u500`, 6144, `4658d3d01c0131c283a30cebd12e76754d41a84a`, `aa757e13`, ideal |
| `ti99.4grom1` | TI-99/4 TI BASIC first GROM | optional | no | `994_grom1.u501`, 6144, `6d849a76011273a069a98ed0c3feaf13831c942f`, `c863e460`, ideal |
| `ti99.4grom2` | TI-99/4 TI BASIC second GROM | optional | no | `994_grom2.u502`, 6144, `725e3f26f8c819f356e4bb405b4102b5ae1e0e70`, `b0eda548`, ideal |
| `ti99.speech1` | TI-99/4A Speech Synthesizer first vocabulary ROM | optional | no | `Speech Synthesizer first vocabulary ROM`, 16384, `0ef4f178716b575a1c0c970c56af8a8d97561ffe`, `1f58b571`, ideal |
| `ti99.speech2` | TI-99/4A Speech Synthesizer second vocabulary ROM | optional | no | `Speech Synthesizer second vocabulary ROM`, 16384, `a367242c2c96cebf0e2bf21862f3f6734b2b3020`, `65d00401`, ideal |
| `ti99.disk1` | TI-99/4A Disk controller first DSR ROM | optional | no | `Disk controller first DSR ROM`, 4096, `0c24fb4944843ad3f08b0b139244a6bb05e1c6c2`, `693c6b6e`, ideal |
| `ti99.disk2` | TI-99/4A Disk controller second DSR ROM | optional | no | `Disk controller second DSR ROM`, 4096, `3646c3bcd2dce16b918ee01ea65312f36ae811d2`, `2c921087`, ideal |
| `ti99.bwg` | SNUG BwG disk controller DSR ROM | optional | no | `BwG DSR ROM`, 32768, `6ad77033ed268f986d9a5439e65f7d391c4b7651`, `06f1ec89`, ideal |
| `ti99.corcomp1` | CorComp disk controller first DSR ROM | optional | no | `CorComp first DSR ROM`, 8192, `bd30103d80c43d4b35e0669145cef7b5c6b9813b`, `f010e273`, ideal |
| `ti99.corcomp2` | CorComp disk controller second DSR ROM | optional | no | `CorComp second DSR ROM`, 8192, `7744f777b51eedf614f766576bbc3f8c2c2e0042`, `0cad8f5b`, ideal |
| `ti99.myarc` | Myarc DDCC-1 disk controller DSR ROM | optional | no | `Myarc DDCC-1 DSR ROM`, 8192, `17af3130d3631b1bc1aa4d7e32a1b1feb66bbfb6`, `042968a9`, ideal |
| `ti99.xb_c` | TI Extended BASIC v110 module, ROM at &6000 (part C), put in for a disk that is started | optional | no | `phm3026c.bin`, 8192, `d0be337b61552f7ac49d52872f66eb6ef549a774`, `bd8addb9`, ideal |
| `ti99.xb_d` | TI Extended BASIC v110 module, its second ROM bank (part D) | optional | no | `phm3026d.bin`, 8192, `db2850db78431d89de85dd573e6df76151b25aba`, `44c4d8a8`, ideal |
| `ti99.xb_g` | TI Extended BASIC v110 module, GROMs (part G) | optional | no | `phm3026g.bin`, 32768, `ac30cc0ba075661b9c853b3fda47b4f4accbe25c`, `1a977b8c`, ideal |

## Jupiter Ace (`jupace`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `jupace.rom-a` | Jupiter Ace ROM, first half (jupace_rom-a.z1) | **required** | no | `Jupiter Ace rom-a.z1`, 4096, `8fa97eb71e5dd17c7d190c6587ee3840f839347c`, `dc8438a5`, ideal |
| `jupace.rom-b` | Jupiter Ace ROM, second half (jupace_rom-b.z2) | **required** | no | `Jupiter Ace rom-b.z2`, 4096, `98c5d4bcd74bcf014268cf4c00b2007ea5cc21f3`, `4009f636`, ideal |
| `jupace.sp0256` | SP0256-AL2 speech ROM (jupace_sp0256-al2.ic1), for the speech add-on | optional | no | `SP0256-AL2`, 2048, `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc`, `b504ac15`, ideal |
| `jupace.dos` | Deep Thought DOS ROM (jupace_dos_4.bin), for the disk interface | optional | no | `Deep Thought DOS 4`, 4096, `53ddcced6ae2feafd687a3b55864726656b71412`, `04c70448`, ideal |

## VTech Laser 200 / VZ200 (`vtech`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vtech.laser200_u09` | Laser 200/VZ-200 BASIC ROM (low 8K) | **required** | no | `laser200_vtechv12.u09`, 8192, `6aed8872a0818be8e1b08ecdfd92acbe57a3c96d`, `99412d43`, ideal |
| `vtech.laser200_u10` | Laser 200/VZ-200 BASIC ROM (high 8K) | **required** | no | `laser200_vtechv12.u10`, 8192, `9d8fb3d24f3d4175b485cf081a2d5b98158ab2fb`, `e4c24e8b`, ideal |
| `vtech.laser110_u09` | Laser 110 BASIC ROM (low 8K) | optional | no | `laser110_vtechv12.u09`, 8192, `6aed8872a0818be8e1b08ecdfd92acbe57a3c96d`, `99412d43`, ideal |
| `vtech.laser110_u10` | Laser 110 BASIC ROM (high 8K) | optional | no | `laser110_vtechv12.u10`, 8192, `9d8fb3d24f3d4175b485cf081a2d5b98158ab2fb`, `e4c24e8b`, ideal |
| `vtech.laser210_u09` | Laser 210/VZ-200 BASIC V2.0 ROM (low 8K) | optional | no | `laser210_vtechv20.u09`, 8192, `6e66a309b8e6dc4f5b0b44e1ba5f680467353d66`, `cc854fe9`, ideal |
| `vtech.laser210_u10` | Laser 210/VZ-200 BASIC V2.0 ROM (high 8K) | optional | no | `laser210_vtechv20.u10`, 8192, `8f3c8f24f97ebb98f3c88d4e4ba1f91ffd563440`, `7060f91a`, ideal |
| `vtech.vz200_u9` | VZ-200 Enhanced BASIC V1.01 ROM | optional | no | `vz200_vz200_v101.u9`, 8192, `eb3f3c8cf0cfa7acd646e89a90a3edf9e556cab6`, `70340b97`, ideal |
| `vtech.laser310_v20` | Laser 310/VZ-300 BASIC V2.0 ROM | optional | no | `laser310_vtechv20.u12`, 16384, `f216c266bc09b0dbdbad720796e5ea9bc7d91e53`, `613de12c`, ideal |
| `vtech.laser310_v21` | Laser 310/VZ-300 BASIC V2.1 ROM | optional | no | `laser310_vtechv21.u12`, 16384, `5ba14a7a2eedca331b033901080fa5d205e245ea`, `f7df980f`, ideal |
| `vtech.vzdos` | VZ DOS disk controller ROM | optional | no | `vtech_fdc_vzdos.rom`, 8192, `59d1cbcfa6c5e1906a32704fbf0d9670f0d1fd8b`, `b6ed6084`, ideal |

## MZ (`mz`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mz.800` | MZ-800 monitor and character ROM | optional | no | `9Z-504M`, 16384, `950ce4b51429916f8036e41ba6130fac149b36e4`, `600d17e1`, ideal |
| `mz.willy_en` | Willy (English) | optional | no | `Willy (English)`, 16384, `84a0316a3a52e6ad5c9d0f1c7365fca06f069566`, `f98b4bea`, ideal |
| `mz.willy_ge` | Willy (German) | optional | no | `Willy (German)`, 16384, `68d988c816b644b4e52d2474a9159311d47c3790`, `2471034f`, ideal |
| `mz.willy_jap` | Willy (Japanese) | optional | no | `Willy (Japanese)`, 16384, `02647816cc33ba2162f84997974f7fe3bab1323a`, `92bbf0a3`, ideal |
| `mz.1500` | MZ-1500 monitor (9Z-502M) | optional | no | `MZ-1500 monitor (9Z-502M)`, 10240, `c2ad8af2ef00db32afde54d5741b07de5d4da16a`, `643db428`, ideal |
| `mz.1e14` | MZ-1E14 Quick Disk ROM | optional | no | `MZ-1E14 Quick Disk ROM`, 4096, `480abdb2c36def1c9ae50ae95e70a6b8d91b2575`, `7f1ea53a`, ideal |
| `mz.700` | MZ-700 monitor ROM (1Z-013A) | optional | no | `MZ-700 monitor ROM (1Z-013A)`, 4096, `ef8f7399e86c1dc638a5cb83efdb73369c2b5735`, `4c6c6b7b`, ideal |
| `mz.700cg` | MZ-700 character ROM (Europe) | optional | no | `MZ-700 character ROM (Europe)`, 4096, `5128ad179a702f8e0bd9910a58bad8fbe4c20167`, `42b9e8fb`, ideal |
| `mz.700j` | MZ-700 monitor ROM (1Z-009B) | optional | no | `MZ-700 monitor ROM (1Z-009B)`, 4096, `7b10d7965c541393e33a265bcf71a00314d2db7a`, `ab1fbe6f`, ideal |
| `mz.700jcg` | MZ-700 character ROM (Japan) | optional | no | `MZ-700 character ROM (Japan)`, 4096, `bd2cc750f2d2f63e50a59786668509e81a276e32`, `425eedf5`, ideal |
| `mz.80k` | MZ-80K monitor ROM (SP-1002) | optional | no | `MZ-80K monitor ROM (SP-1002)`, 4096, `518ffbe2333582ab36e6d76d1e03879a246ffa1c`, `2223e677`, ideal |
| `mz.80kcg` | MZ-80K character ROM (Europe) | optional | no | `MZ-80K character ROM (Europe)`, 2048, `6d4d120bd0e3a8c781c581e3c379a39db610a4d2`, `9b2fb88b`, ideal |
| `mz.80kjcg` | MZ-80K character ROM (Japan) | optional | no | `MZ-80K character ROM (Japan)`, 2048, `7058e565f338f5ec2bba85c19c9671e5c4fe258e`, `bffe3312`, ideal |
| `mz.80a` | MZ-80A monitor ROM (SA-1510) | optional | no | `MZ-80A monitor ROM (SA-1510)`, 4096, `3c2180c52fc470131ba668a6c16e77656adeccf8`, `ae63ab39`, ideal |
| `mz.80acg` | MZ-80A character ROM | optional | no | `MZ-80A character ROM`, 2048, `e8aefbdb48a63e5f96692af868c353ca7e1bfcd2`, `a87c2e2b`, ideal |
| `mz.80ktc` | MZ-80K monitor ROM (TC) | optional | no | `MZ-80K monitor ROM (TC)`, 4096, `2bbeff916c2fa8991e718070ca4195beb45e0848`, `19ed6546`, ideal |
| `mz.80kv44` | MZ-80K monitor ROM (V4.4) | optional | no | `MZ-80K monitor ROM (V4.4)`, 4096, `718904c011dfcfcfabbb7dbdaaa35b9f3ac41baf`, `d66af028`, ideal |
| `mz.80kfd` | MZ-80K floppy interface ROM (MZ-80FD) | optional | no | `MZ-80K floppy interface ROM (MZ-80FD)`, 1024, `1f60027e8739313962a37edbf98172df7062df49`, `d36505e0`, ideal |
| `mz.1e05` | MZ-700 floppy interface ROM (MZ-1E05) | optional | no | `MZ-700 floppy interface ROM (MZ-1E05)`, 4096, `8e9ba9ae25b1e527857862656f626fcf2d015401`, `6bd86d01`, ideal |

## TRS-80 MC-10 & Matra Alice (`mc10`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mc10.mc10` | TRS-80 MC-10 BASIC ROM | **required** | no | `mc10.rom`, 8192, `4afff2b4c120334481aab7b02c3552bf76f1bc43`, `11fda97e`, ideal |
| `mc10.alice` | Matra Alice BASIC ROM | optional | no | `alice.rom`, 8192, `c2166b91e6396a311f486832012aa43e0d2b19f8`, `f876abe9`, ideal |
| `mc10.alice32` | Matra Alice 32/90 BASIC ROM | optional | no | `alice32.rom`, 16384, `f34e61c3cf711fb59ff4f1d4c0d2863dab0ab5d1`, `c3854ddf`, ideal |
| `mc10.alice32.charset` | Matra Alice 32/90 EF9345 character ROM | optional | no | `charset.rom`, 8192, `d0ef530be33bfc296314e7152302d95fdf9520fc`, `b2f49eb3`, ideal |

## Camputers Lynx (`lynx`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `lynx.lynx48_1` | Lynx 48K BASIC ROM 1 (IC46, 8K) | optional | no | `lynx48-1.ic46 (set 1)`, 8192, `7ded5184561168e159a30fa8e9d3fde5e52aa91a`, `56feec44`, ideal |
| `lynx.lynx48_2` | Lynx 48K BASIC ROM 2 (IC45, 8K) | optional | no | `lynx48-2.ic45 (set 1)`, 8192, `c08a78ecb4eb05baa4c52488fce3648cd2688744`, `d894562e`, ideal |
| `lynx.lynx48_1b` | Lynx 48K BASIC ROM 1, second set (IC46, 8K) | optional | no | `lynx4811.ic46 (set 2)`, 8192, `c7b30a28d99b38dbe63a1314c78e3e614287143b`, `a933e577`, ideal |
| `lynx.lynx48_2b` | Lynx 48K BASIC ROM 2, second set (IC45, 8K) | optional | no | `lynx4812.ic45 (set 2)`, 8192, `259d124f05367a96f891790f9418cc9c7798e2f8`, `3d3fdd0e`, ideal |
| `lynx.lynx96_1` | Lynx 96K BASIC ROM 1 (IC46, 8K) | optional | no | `lynx9646.ic46`, 8192, `77a4af7557382003d697d08f364839e2dc28f063`, `f86c5514`, ideal |
| `lynx.lynx96_2` | Lynx 96K BASIC ROM 2 (IC45, 8K) | optional | no | `lynx9645.ic45`, 8192, `3fca46bd68422d34c6cd801dd904507e52bd8846`, `f596b9a3`, ideal |
| `lynx.lynx96_3` | Lynx 96K extension ROM (IC44, 4K) | optional | no | `lynx9644.ic44`, 4096, `c372a8d26399b9b45e615b674d61ccda76491b8b`, `4b96b0de`, ideal |
| `lynx.lynx96_scorpion` | Lynx 96K Scorpion extension ROM (IC44, 8K) | optional | no | `skorprom.ic44 (Scorpion v2.1)`, 8192, `c707bdcecef79774c2a8a23d1f3e9ba382cb9304`, `698d3de9`, ideal |
| `lynx.lynx96_danish` | Lynx 96K Danish extension ROM (IC44, 8K) | optional | no | `danish96k3.ic44`, 8192, `0a57394cd986c5b338b38d514e894bace7f6e47b`, `795c22ea`, ideal |
| `lynx.lynx128_1` | Lynx 128K ROM 1 (IC1, 8K) | optional | no | `lynx128-1.ic1`, 8192, `36567c2fbd9cf72f758e8cb80c21cb4d82040752`, `65d292ce`, ideal |
| `lynx.lynx128_2` | Lynx 128K ROM 2 (IC2, 8K) | optional | no | `lynx128-2.ic2`, 8192, `e12a7ebea3fae5eb375c03e848dbb81070d9d189`, `23288773`, ideal |
| `lynx.lynx128_3` | Lynx 128K ROM 3 (IC3, 8K) | optional | no | `lynx128-3.ic3`, 8192, `1092367b2af51c72ce9be367179240d692aeb131`, `9827b9e9`, ideal |
| `lynx.dosrom` | Lynx DOS ROM (the 96K's and 128K's disk system, 8K) | optional | no | `dosrom.rom`, 8192, `e77f0ca99790551a7122945f3194516b2390fb69`, `011e106a`, ideal |

## Mattel Aquarius (`aquarius`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `aquarius.rom` | Aquarius 8K system ROM (BASIC, S1) | **required** | no | `aq.u2 (S1)`, 8192, `58019da049b611a07adc6456cc9d77d92423d62a`, `28d0fdbd`, ideal |
| `aquarius.char` | Aquarius 2K character ROM (256 characters of 8 x 8) | **required** | no | `aq2.u5`, 2048, `3588c0267c67dfbbda615bcf8dc3d3a5c5bd815a`, `e117f57c`, ideal |
| `aquarius.rom_s2` | Aquarius II 8K S2 system ROM (the Aquarius II's BASIC) | optional | no | `aq_s2.u2`, 8192, `02c8ee11e911d1aa346812492d14284b6870cb3e`, `5cfa5b42`, ideal |
| `aquarius.aq2_2` | Aquarius II 4K extension ROM (at &2000) | optional | no | `aq2_2.rom`, 4096, `6ee8571a93b9b371dfdd26334ae886a69c5b3daf`, `c95117c6`, ideal |
| `aquarius.aqdos` | Aquarius Quick Disk AQ-DOS ROM (8K, the Quick Disk cartridge's) | optional | no | `qd1_02.bin (AQ-DOS 1.02)`, 8192, `5520ed2aa36ae6ff2cd7d9b496590b877d388396`, `1875ac79`, ideal<br>`qd1_01.bin (AQ-DOS 1.01)`, 8192, `94a0a0e947d44ffb1139e2776b4f7cf59a21b875`, `acd84c35`, acceptable |

## Thomson (`thomson`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `thomson.to7` | TO7 monitor | **required** | no | `to7_to7.rom`, 6144, `23a2f84b03c01d385cc1923c8ece95c43756297a`, `0e7826da`, ideal |
| `thomson.to770` | TO7/70 monitor | optional | no | `to770_to770.rom`, 6144, `cd34474c0bcc758f6d71c90fbd40cef379d61374`, `89518862`, ideal |
| `thomson.mo5` | MO5 monitor | optional | no | `mo5_mo5.rom`, 4096, `36ce2d3df1866ec2fe368c1c28757e2f5401cf44`, `f0ea9140`, ideal |
| `thomson.basic` | MO5 BASIC | optional | no | `mo5_basic5.rom`, 12288, `512dd40fb45bc2b51a24c84b3723a32bc8e80c06`, `c2c11b9d`, ideal |
| `thomson.mo5e` | MO5E BASIC and monitor | optional | no | `mo5e_mo5e.bin`, 16384, `0f60c8ad391c48b2e7d02b646509586ad34b7417`, `56f11cf3`, ideal |
| `thomson.monitor_e` | MO5E monitor | optional | no | `mo5_mo5e_mo5e.rom`, 4096, `f17a7a59baf2819ec80991b34b204795536a5e01`, `6520213a`, ideal |
| `thomson.basic_e` | MO5E BASIC | optional | no | `mo5_mo5e_basic5e.rom`, 12288, `b37e2b1afbfba368c19be87b3bf61dfe6ad8b0bb`, `934a72b2`, ideal |
| `thomson.mo5nr_basicn_0` | MO5 NR BASIC bank 0 | optional | no | `mo5nr_basicn-0.rom`, 12288, `62fbfd6d4ca837f6cb8ed37f828eca97f80e6200`, `fae9e691`, ideal |
| `thomson.mo5nr_basicn_1` | MO5 NR BASIC bank 1 | optional | no | `mo5nr_basicn-1.rom`, 12288, `1bd961314e16e460d37a65f5e7f4acf5604fbb17`, `cf134dd7`, ideal |
| `thomson.mo5nr_basicn_2` | MO5 NR BASIC bank 2 | optional | no | `mo5nr_basicn-2.rom`, 16384, `ea3220bbae991e08259d38a7ea24533b2bb86418`, `b69d2e0d`, ideal |
| `thomson.mo5nr_basicn_3` | MO5 NR BASIC bank 3 | optional | no | `mo5nr_basicn-3.rom`, 16384, `c38b0be404d8af6f409a1b52cb79a4e10fc33177`, `7785610f`, ideal |
| `thomson.mo5nr_mo5nr_0` | MO5 NR monitor bank 0 | optional | no | `mo5nr_mo5nr-0.rom`, 4096, `7429cc0c15475398b5ab514cb3d3efdc71cf082f`, `06e31115`, ideal |
| `thomson.mo5nr_mo5nr_1` | MO5 NR monitor bank 1 | optional | no | `mo5nr_mo5nr-1.rom`, 4096, `2ff6480ce9e30acc4c89b6113d7c8ea6095d90a5`, `7cda17c9`, ideal |
| `thomson.mo6_basic6_0` | MO6 BASIC bank 0 | optional | no | `mo6_basic6-0.rom`, 12288, `fccbf69cbc6deba45a767a26cd6454cf0eedfc2b`, `18789833`, ideal |
| `thomson.mo6_basic6_1` | MO6 BASIC bank 1 | optional | no | `mo6_basic6-1.rom`, 12288, `47487d2bc4c9a9c09c733bd89c49693c52e262de`, `c9b4d6f4`, ideal |
| `thomson.mo6_basic6_2` | MO6 BASIC bank 2 | optional | no | `mo6_basic6-2.rom`, 16384, `c0231fdb3bcccbbb10c1f93cc529fc3b96dd3f4d`, `08eac9bb`, ideal |
| `thomson.mo6_basic6_3` | MO6 BASIC bank 3 | optional | no | `mo6_basic6-3.rom`, 16384, `301b6366269181b74cb5d7ccdf5455b7290ae99b`, `19d66dc4`, ideal |
| `thomson.mo6_mo6_0` | MO6 monitor bank 0 | optional | no | `mo6_mo6-0.rom`, 4096, `b57fcda69c95f0c97c5cb0605d17c49a0c630300`, `0446eef6`, ideal |
| `thomson.mo6_mo6_1` | MO6 monitor bank 1 | optional | no | `mo6_mo6-1.rom`, 4096, `24e2232f582ce04f260acd8e9ec710468a81505c`, `eb6df8d4`, ideal |
| `thomson.mo6_pro128_basico_0` | PC 128 BASIC bank 0 | optional | no | `mo6_pro128_basico-0.rom`, 12288, `d6b77e694fa85e1114293448e5a64f6e2cf46c22`, `98b10d5e`, ideal |
| `thomson.mo6_pro128_basico_1` | PC 128 BASIC bank 1 | optional | no | `mo6_pro128_basico-1.rom`, 12288, `51db1cd03b3891e212a24aa6563b09968930d897`, `721d2124`, ideal |
| `thomson.mo6_pro128_basico_2` | PC 128 BASIC bank 2 | optional | no | `mo6_pro128_basico-2.rom`, 16384, `617d4e4979842bea2c21ef7f8c50f3b08b15239a`, `135438ab`, ideal |
| `thomson.mo6_pro128_basico_3` | PC 128 BASIC bank 3 | optional | no | `mo6_pro128_basico-3.rom`, 16384, `3e94e182bacbb55bb07be2af4c76c0b0df47b3bf`, `2c2befa6`, ideal |
| `thomson.mo6_pro128_pro128_0` | PC 128 monitor bank 0 | optional | no | `mo6_pro128_pro128-0.rom`, 4096, `2685cca841f405a37ef48b0115f90c865ce79d0f`, `a8aef291`, ideal |
| `thomson.mo6_pro128_pro128_1` | PC 128 monitor bank 1 | optional | no | `mo6_pro128_pro128-1.rom`, 4096, `269f2eb3e3452014b8d1f0f9e1c63fe56375a863`, `5b3340ec`, ideal |
| `thomson.to8_basic8_0` | TO8 BASIC bank 0 | optional | no | `to8_basic8-0.rom`, 16384, `281e535ed9b0f76e620253e9103292b8ff623d02`, `e5a00fb3`, ideal |
| `thomson.to8_basic8_1` | TO8 BASIC bank 1 | optional | no | `to8_basic8-1.rom`, 16384, `ca8941a10db6cc069bf84c773f5e7d7d2c18449e`, `4b241e63`, ideal |
| `thomson.to8_basic8_2` | TO8 BASIC bank 2 | optional | no | `to8_basic8-2.rom`, 16384, `93815ca78d3532192aaa56cbf65b68b0f10f1b8a`, `0f5581b3`, ideal |
| `thomson.to8_basic8_3` | TO8 BASIC bank 3 | optional | no | `to8_basic8-3.rom`, 16384, `3208e0d7d90241a327ed24e4921303f16e167bd5`, `f552e7e3`, ideal |
| `thomson.to8_to8_0` | TO8 monitor bank 0 | optional | no | `to8_to8-0.rom`, 8192, `0a4952f0ca002d82ac83755e1f694d56399413b2`, `3c4a640a`, ideal |
| `thomson.to8_to8_1` | TO8 monitor bank 1 | optional | no | `to8_to8-1.rom`, 8192, `a4a55a6e2c74bca15951158c5164970e922fc1c1`, `cb9bae2d`, ideal |
| `thomson.to8_to8d_to8d_0` | TO8D monitor bank 0 | optional | no | `to8_to8d_to8d-0.rom`, 8192, `6705100cd337fffb26ce999302b55fb71557b128`, `30ea4950`, ideal |
| `thomson.to8_to8d_to8d_1` | TO8D monitor bank 1 | optional | no | `to8_to8d_to8d-1.rom`, 8192, `8521613ac00e04dd94b69e771aeaefbf4fe97bf7`, `926cf0ca`, ideal |
| `thomson.to9p_basicp_0` | TO9+ BASIC bank 0 | optional | no | `to9p_basicp-0.rom`, 16384, `281e535ed9b0f76e620253e9103292b8ff623d02`, `e5a00fb3`, ideal |
| `thomson.to9p_basicp_1` | TO9+ BASIC bank 1 | optional | no | `to9p_basicp-1.rom`, 16384, `ca8941a10db6cc069bf84c773f5e7d7d2c18449e`, `4b241e63`, ideal |
| `thomson.to9p_basicp_2` | TO9+ BASIC bank 2 | optional | no | `to9p_basicp-2.rom`, 16384, `93815ca78d3532192aaa56cbf65b68b0f10f1b8a`, `0f5581b3`, ideal |
| `thomson.to9p_basicp_3` | TO9+ BASIC bank 3 | optional | no | `to9p_basicp-3.rom`, 16384, `b667ad09a1181f65059a2cbb4c95421bc544a334`, `ebe9c8d9`, ideal |
| `thomson.to9p_to9p_0` | TO9+ monitor bank 0 | optional | no | `to9p_to9p-0.rom`, 8192, `b30e06127d6e99d4ac5a5bb67881df27bbd9a7e5`, `a2731296`, ideal |
| `thomson.to9p_to9p_1` | TO9+ monitor bank 1 | optional | no | `to9p_to9p-1.rom`, 8192, `7eacbd796e76bc72b872f9700c9b90414899ea0f`, `c52ce315`, ideal |
| `thomson.to9_basic9_0` | TO9 BASIC bank 0 | optional | no | `to9_basic9-0.rom`, 16384, `4b2a8b30cf437858ce978ba7b0dfa2bbd57eb38a`, `c7bac620`, ideal |
| `thomson.to9_basic9_1` | TO9 BASIC bank 1 | optional | no | `to9_basic9-1.rom`, 16384, `5e58a29c2d117fcdb1f5e7ca31dbfffa0f9218f2`, `ea5f3e43`, ideal |
| `thomson.to9_basic9_2` | TO9 BASIC bank 2 | optional | no | `to9_basic9-2.rom`, 16384, `93815ca78d3532192aaa56cbf65b68b0f10f1b8a`, `0f5581b3`, ideal |
| `thomson.to9_basic9_3` | TO9 BASIC bank 3 | optional | no | `to9_basic9-3.rom`, 16384, `0e832670c185694d9abbcebcc3ad90e94eed585d`, `6b5b19e3`, ideal |
| `thomson.to9_soft9_0a` | TO9 software bank 4 | optional | no | `to9_soft9-0a.rom`, 16384, `f32fc39b95890c00571e9f3fbcc2d8e0596fc4a1`, `8cee157e`, ideal |
| `thomson.to9_soft9_0b` | TO9 software bank 6 | optional | no | `to9_soft9-0b.rom`, 16384, `f3604e500329ec0489b05dbab05530322e9463c5`, `033aee3f`, ideal |
| `thomson.to9_soft9_1a` | TO9 software bank 5 | optional | no | `to9_soft9-1a.rom`, 16384, `b97e6b7389398e5706624973c11ee7ddba323ce1`, `cf39ac93`, ideal |
| `thomson.to9_soft9_1b` | TO9 software bank 7 | optional | no | `to9_soft9-1b.rom`, 16384, `0d8e3f1ca347026e906c3d00a0371e8238c44a60`, `214fe527`, ideal |
| `thomson.to9_to9` | TO9 monitor bank 0 | optional | no | `to9_to9.rom`, 8192, `9e99e6ae0285950f007b19161de642a4031fe46e`, `f9278bf7`, ideal |
| `thomson.cd351_0` | CD 90-351 bank 0 | optional | no | `cd90_351_cd-351-0.rom`, 1984, `bab5395ed8bc7c06f9897897f836054e6546e8e8`, `2c0159fd`, ideal |
| `thomson.cd351_1` | CD 90-351 bank 1 | optional | no | `cd90_351_cd-351-1.rom`, 1984, `dcf992c96e7556b2faee6bacd3f744e56998e6ea`, `8e58d159`, ideal |
| `thomson.cd351_2` | CD 90-351 bank 2 | optional | no | `cd90_351_cd-351-2.rom`, 1984, `179e10107d5be91e684069dee80f94847b83201f`, `c9228b60`, ideal |
| `thomson.cd351_3` | CD 90-351 bank 3 | optional | no | `cd90_351_cd-351-3.rom`, 1984, `7118636fb5c597c78c2fce17b02aed5e4ba38635`, `3ca8e5dc`, ideal |
| `thomson.cd90` | CD 90-640 | optional | no | `cd90_640_cd90-640.rom`, 1984, `5c72566c22d8160ef0c75959e1863a1309bbbe49`, `5114c0a5`, ideal |

## Philips VG5000 (`vg5000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vg5000.basic11` | VG-5000 BASIC 1.1 ROM (16K) | **required** | no | `vg5k11.bin`, 16384, `58eccce33cc21fc17bc83921018f531b8001eda3`, `a6f4a0ea`, ideal |
| `vg5000.basic10` | VG-5000 BASIC 1.0 ROM (16K, MAME marks it a bad dump) | optional | no | `vg5k10.bin`, 16384, `5ad1787a6a597b5c3eedb7c3704b649faa9be4ca`, bad |
| `vg5000.charset` | EF9345 character generator ROM (8K, MAME marks it a bad dump) | **required** | no | `charset.rom`, 8192, `d0ef530be33bfc296314e7152302d95fdf9520fc`, `b2f49eb3`, bad |

## Philips P2000 (`p2000t`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `p2000t.monitor` | P2000T/P2000M monitor ROM (4K, both models) | **required** | no | `p2000.rom (MAME p2000t/p2000m)`, 4096, `4dbb28adad30587f2ea536ba116898d459faccac`, `650784a3`, ideal |
| `p2000t.basic` | P2000T BASIC cartridge ROM (16K, Philips Cassette BASIC 1.1) | **required** | no | `p2000t_basic.rom`, 16384, `fb5100436c99634a2592a10dff867f85bcff7aec`, `9d9d38f9`, ideal |
| `p2000t.charset` | P2000M 80-column character generator ROM (2240 bytes: 224 characters of 6 x 10; P2000M only) | optional | no | `p2000.chr (MAME p2000m, bad dump)`, 2240, `4e1c59dc484505de1dc0b1ba7e5f70a54b0d4ccc`, bad |
| `p2000t.charset_upper` | P2000M character generator, lines 1 to 8 (with the other four, used instead of the 2240-byte copy) | optional | no | `p2000m_charrom_upper.bin`, 2048, `07c1d6ad3815a0b5716751e38e063b672e0598c6`, `431fd38b`, ideal |
| `p2000t.charset_lower` | P2000M character generator, lines 9 to 12 | optional | no | `p2000m_charrom_lower.bin`, 1024, `07e6d8edef24613b68916d42b538c0484f9c7611`, `3a3c79ab`, ideal |
| `p2000t.disk_basic` | Disk BASIC cartridge (16K), put in with a disk that needs it | optional | no | `Basic-24.bin`, 16384, `a2a0956c409ed1143604941f601d32372c0e04fb`, `6cb8e392`, ideal |
| `p2000t.pascal` | UCSD Pascal cartridge (16K), put in with its disk | optional | no | `UCSD Pascal.bin`, 16384, `50c405f39c084bc7346206907b3f8bcec2a2b8a0`, `58a11897`, ideal |
| `p2000t.cpm` | Philips CP/M 2.2 cartridge (8K), put in with a CP/M disk | optional | no | `MCPM.bin`, 8192, `8c81089d70c579c2a2ac558896d216254b32837c`, `7e42295f`, ideal |

## Galaksija (`galaksija`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `galaksija.rom_a_v29` | Galaksija ROM A v29 (4K) | optional | no | `Galaksija ROM A v29`, 4096, `aea7a4c0c7ffe1f212f7b9faecfd728862ac6904`, `e6853bc1`, ideal |
| `galaksija.rom_a_v29c` | Galaksija Plus ROM A v29c (4K) | optional | no | `Galaksija Plus ROM A v29c`, 4096, `fdddae2b08d0dc81eb6191a92e60ac411d8150e9`, `5cb8fb2a`, ideal |
| `galaksija.rom_a_v28` | Galaksija ROM A v28 (4K) | optional | no | `Galaksija ROM A v28`, 4096, `ffc6bf2ec09eabdad76604a63f5dd697c30c4358`, `365f3e24`, ideal |
| `galaksija.rom_a_v28p` | Galaksija ROM A v28 patched (4K) | optional | no | `Galaksija ROM A v28 (patched for ROM B)`, 4096, `dfc92163654a756b70f5a446daf49d7534f4c739`, `dc970a32`, ideal |
| `galaksija.rom_b` | Galaksija ROM B v5 (4K) | optional | no | `Galaksija ROM B v5`, 4096, `5d5ab4313a2d0effe7572bb129193b64cab002c1`, `5dc5a100`, ideal |
| `galaksija.rom_c` | Galaksija Plus ROM C (4K) | optional | no | `Galaksija Plus ROM C`, 4096, `b507b9026844eeb757547679907394aa42055eee`, `d4cfab14`, ideal |
| `galaksija.chr_mipro` | Galaksija character ROM (Mipro, 2K) | optional | no | `Mipro character ROM`, 2048, `cc73b0386b84383b4841e58a1c328cb67b0121d8`, `fd77b6d2`, ideal |
| `galaksija.chr_eling` | Galaksija character ROM (Eling, 2K) | optional | no | `Eling character ROM`, 2048, `19429a61dc5e55ddec3242a8f695e06dd7961f88`, `5c3b5bb5`, ideal |

## Dick Smith Super-80 (`super80`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `super80.u26` | Super-80 V1.2 monitor/BASIC ROM (u26, 4K) | **required** | no | `super80.u26 (V1.2)`, 4096, `2c4fcd943aa9bf7419d58fbc0e28ffb89ef22e0b`, `6a6a9664`, ideal |
| `super80.u33` | Super-80 monitor/BASIC ROM (u33, 4K) | **required** | no | `super80.u33`, 4096, `2179a61f80372cd49e122ad3364773451531ae85`, `cf8020a8`, ideal |
| `super80.u42` | Super-80 BASIC ROM (u42, 4K) | **required** | no | `super80.u42`, 4096, `d644ca3b399c1a8902f365c6095e0bbdcea6733b`, `a1c6cb75`, ideal |
| `super80.u27` | Super-80 V1.2 character generator (2513 PROM, 1K) | **required** | no | `super80.u27`, 1024, `3667b97c6136da4761937958f281609690af4081`, `d1e4b3c6`, ideal |
| `super80d.u26` | Super-80 V2.2 monitor/BASIC ROM (u26, 4K) | optional | no | `super80d.u26`, 4096, `87b94cc101a5948ce590211c68272e27f4cbe95a`, `cebd2613`, ideal |
| `super80d.u27` | Super-80 V2.2 character generator (2716 EPROM, 2K) | optional | no | `super80d.u27`, 2048, `8096f21c914fa76df5d23f74b1f7f83bd8645783`, `cb4c81e2`, ideal |
| `super80d.mds.u26` | Super-80 MDS original monitor ROM (u26, 4K) | optional | no | `super80f.u26`, 4096, `b47298ee028924612e9728bb2debd0f47399add7`, `d39775f0`, ideal |
| `super80d.mds_upgraded.u26` | Super-80 MDS upgraded monitor ROM (u26, 4K) | optional | no | `super80g.u26`, 4096, `69d7627033d62bd4e886ccc136e89f1524d38f47`, `7386f507`, ideal |
| `super80e.u26` | Super-80 El Graphix 4 monitor/BASIC ROM (u26, 4K) | optional | no | `super80e.u26`, 4096, `3ae30b3cab599fca77d5e461f3ec1acf404caf07`, `bdc668f8`, ideal |
| `super80e.u27` | Super-80 El Graphix 4 character generator (2732 EPROM, 4K) | optional | no | `super80e.u27`, 4096, `ffaa6d6a2c5dacc5a6651514e6707175a32e83e8`, `ebe763a7`, ideal |
| `super80m.8r0.u26` | Super-80M 8R0 monitor ROM (u26, 4K) | optional | no | `s80-8r0.u26`, 4096, `750d984abc013a3344628300288f6d1ba140a95f`, `48d410d8`, ideal |
| `super80m.8r0.u33` | Super-80M 8R0 monitor ROM (u33, 4K) | optional | no | `s80-8r0.u33`, 4096, `4951b127888c1f3153004cc9fb386099b408f52c`, `9765793e`, ideal |
| `super80m.8r0.u42` | Super-80M 8R0 BASIC ROM (u42, 4K) | optional | no | `s80-8r0.u42`, 4096, `fe26b54dec14e1c4911d996c9ebd084a38dcb691`, `5f65d94b`, ideal |
| `super80m.v37.u26` | Super-80M V3.7 monitor ROM (u26, 4K) | optional | no | `s80-v37.u26`, 4096, `1765105df4e4af83d56cafb88e158ed462d4709e`, `46043035`, ideal |
| `super80m.v37.u33` | Super-80M V3.7 monitor ROM (u33, 4K) | optional | no | `s80-v37.u33`, 4096, `0a2c25834074ce44bf12ac8532b4add492bcf950`, `afb52b15`, ideal |
| `super80m.v37.u42` | Super-80M V3.7 BASIC ROM (u42, 4K) | optional | no | `s80-v37.u42`, 4096, `f43fc47ddb5c12bffffa63488301cd5eb386cc9a`, `7344b27a`, ideal |
| `super80m.8r2.u26` | Super-80M 8R2 monitor ROM (u26, 4K) | optional | no | `s80-8r2.u26`, 4096, `15647614be9300cdd2956da913e83234c36b36a9`, `1e166c8c`, ideal |
| `super80m.8r3.u26` | Super-80M 8R3 monitor ROM (u26, 4K) | optional | no | `s80-8r3.u26`, 4096, `c53f8eef82e8f943642f6ddfc2cb1bfdc32d25ca`, `ee7dd90b`, ideal |
| `super80m.8r4.u26` | Super-80M 8R4 monitor ROM (u26, 4K) | optional | no | `s80-8r4.u26`, 4096, `f26b5ecc33fd44b05b1f199d79e0f072ec8d0e23`, `637d001d`, ideal |
| `super80m.8r5.u26` | Super-80M 8R5 monitor ROM (u26, 4K) | optional | no | `s80-8r5.u26`, 4096, `f352d54e84e94bf299726dc3af4eb7b2d06d317c`, `294f217c`, ideal |
| `super80r.u26` | Super-80R MCE original monitor ROM (u26, 4K) | optional | no | `super80r.u26`, 4096, `8e275ecf5141b93f86e45ff8a735b965ea3e8d44`, `01bb6406`, ideal |
| `super80r.u26s` | Super-80R MCE upgraded monitor ROM (u26, 4K) | optional | no | `super80s.u26`, 4096, `b3f4667633e0a4eb8577e39b5bd22e1f0bfbc0a9`, `3e29d307`, ideal |
| `super80r.ic24` | Super-80R/V 6845 character generator (2716 EPROM, 2K) | optional | no | `s80hmce.ic24`, 2048, `7ba613d70a37a6b738dcd80c2bb9988ff1f011ef`, `a6488a1e`, ideal |
| `super80v.u26` | Super-80V V3.7v monitor ROM (u26, 4K) | optional | no | `s80-v37v.u26`, 4096, `ef66af9c44c651c65a21d5bda939ffa100078c08`, `01e0c0dd`, ideal |
| `super80v.u33` | Super-80V V3.7v monitor ROM (u33, 4K) | optional | no | `s80-v37v.u33`, 4096, `04f355bea3470a7d9ea23bb2811f6af7d81dc400`, `812ad777`, ideal |
| `super80v.u42` | Super-80V V3.7v BASIC ROM (u42, 4K) | optional | no | `s80-v37v.u42`, 4096, `57b0264c805da99234ab5e8e028fca456851a4f9`, `e02e736e`, ideal |

## Microbee (`microbee`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `microbee.bas510a` | MICROBEE Basic 5.10 ROM (4K, ic25) | **required** | no | `bas510a.ic25`, 4096, `f36fd0afb3f1df26edc67919e78000b762b6cbcb`, `2ca47c36`, ideal |
| `microbee.bas510b` | MICROBEE Basic 5.10 ROM (4K, ic27) | **required** | no | `bas510b.ic27`, 4096, `dcbdd9df78b4b6b2972de2e4050dabb8ae9c3f5a`, `a07a0c51`, ideal |
| `microbee.bas510c` | MICROBEE Basic 5.10 ROM (4K, ic28) | **required** | no | `bas510c.ic28`, 4096, `9b46458e5755e2c16cdb191a6a70df6de9fe0271`, `906ac00f`, ideal |
| `microbee.bas510d` | MICROBEE Basic 5.10 ROM (4K, ic30) | **required** | no | `bas510d.ic30`, 4096, `c0fea9fd0e25beb9faa7424db8efd07cf8d26c1b`, `61727323`, ideal |
| `microbee.charrom.ic13` | MICROBEE 16K Standard character ROM (2K, ic13) | **required** | no | `charrom.ic13`, 2048, `a3cd4f5d0d3c71137cd1f0f650db83333a2e3597`, `b149737b`, ideal |
| `microbee.prom.ic16` | MICROBEE foreground colour PROM (32 bytes, 82s123.ic16) | **required** | no | `82s123.ic16`, 32, `0454051697b23e4561744466fb31e7a133d02246`, `79fa1e9d`, ideal |
| `microbee.bas522.low` | MICROBEE 32K IC/PC85 Basic ROM, low half (8K, ic5) | optional | no | `bas522e.ic5 / bas522d.ic5`, 8192, `a158f7803296766160e1f258dfc46134735a9477`, `7896a696`, ideal |
| `microbee.bas522e.high` | MICROBEE 32K IC/PC85 Basic ROM, high half (8K, ic10) | optional | no | `bas522e.ic10`, 8192, `332844433763331e9483409cd7da3f90ac58259d`, `b21d9679`, ideal<br>`bas522d.ic10`, 8192, `a5383067bc712123849710d8b69cbd879d17a61f`, `523a38ff`, acceptable |
| `microbee.telcom10` | MICROBEE Telcom 1.0 NET ROM (4K, telcom10.mbn) | optional | no | `telcom10.mbn`, 4096, `c73dc4dcf4c69419842fa4b52aa92e86924a2e2b`, `d1617e4f`, ideal |
| `microbee.wbee12` | MICROBEE Wordbee 1.2 PAK ROM (8K, wbee12.mbp) | optional | no | `wbee12.mbp`, 8192, `33b3995988fc51ddef1568e160dfe699867adbd5`, `0fc21cb5`, ideal |
| `microbee.help1` | MICROBEE Help 1 PAK ROM (8K, help1.mbp) | optional | no | `help1.mbp`, 8192, `5ed30636f48e9d208ce2da367ba4425782a5bce3`, `d34fae54`, ideal |
| `microbee.bas525a` | MICROBEE PC85 Basic ROM, low half (8K, bas525a.rom) | optional | no | `bas525a.rom`, 8192, `0495308c7e1d84b5989a3af6d3b881f4580b2641`, `a6e02afe`, ideal |
| `microbee.bas525b` | MICROBEE PC85 Basic ROM, high half (8K, bas525b.rom) | optional | no | `bas525b.rom`, 8192, `dd288f3e6737627f50d3d2a49df3e57c423d3118`, `245dd36b`, ideal |
| `microbee.telcom321a` | MICROBEE Telcom 3.21a NET ROM (8K, telcom321a.mbn) | optional | no | `telcom321a.mbn`, 8192, `c45b8d03629e86231c6b256a7435abd87d8872a4`, `36852a11`, ideal |
| `microbee.wbee13r3` | MICROBEE Wordbee 1.3r3 PAK ROM (8K, wbee13r3.mbp) | optional | no | `wbee13r3.mbp`, 8192, `5af1b8d21a0f21534ed1833ae919dbbc6ca973e2`, `d7c58b7b`, ideal |
| `microbee.help2` | MICROBEE Help 2 PAK ROM (8K, help2.mbp) | optional | no | `help2.mbp`, 8192, `1456abc6ed0501a3b15a99b4302750843293ae5f`, `a4f1fa90`, ideal |
| `microbee.shell` | MICROBEE Shell PAK ROM (8K, shell.mbp) | optional | no | `shell.mbp`, 8192, `8edc086710cb558f2146d660eddc8a18ba6a141c`, `5a2c7cd6`, ideal |
| `microbee.charrom` | MICROBEE character ROM (4K, charrom.bin) | optional | no | `charrom.bin`, 4096, `e57ac94e03638075dde68a0a8c834a4f84ba47b0`, `1f9fcee4`, ideal |
| `microbee.prom.ic7` | MICROBEE foreground colour PROM (32 bytes, 82s123.ic7) | optional | no | `82s123.ic7`, 32, `0ee72377831c21339360c376f7248861d476dc20`, `61b9c16c`, ideal |
| `microbee.56kb` | MICROBEE 56K/64K disk model BIOS ROM (4K, 56kb.rom) | optional | no | `56kb.rom`, 4096, `b6056339402a6b2677b0e6c57bd9b78a62d20e4f`, `28211224`, ideal |
| `microbee.bn54` | MICROBEE 128K BIOS ROM (8K, bn54.bin) | optional | no | `bn54.bin`, 8192, `46e1a5cfd5795b8cf528bacf9dc79398ff7d64af`, `995c53db`, ideal |
| `microbee.silver` | MICROBEE 128K banking PAL (16K, silver.u39; undumped, the 256TC's is used) | optional | no | `silver.u39`, 16384, `781fe648488dec90185760f8e081e488b73b68bf`, bad |

## SC-3000 (`sc3000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sc3000.sf7000` | SF-7000 Super Control Station IPL ROM (8K; needed when the SF-7000 is fitted) | optional | no | `SF-7000 IPL ROM (ipl.rom)`, 8192, `77339a6db2593aadc638bed77b8e9bed5d9d87e3`, `d76810b8`, ideal |
| `sc3000.multivision` | Othello Multivision ROM (16K; needed for the FG-1000 and FG-2000) | optional | no | `Othello Multivision ROM (omvbios.bin)`, 16384, `6d7c64dd60dee4a33061d3d3a7c2ed190d895cdb`, `c5a67b95`, ideal |

## Radio-86RK (`radio86rk`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `radio86rk.bios` | Radio-86RK monitor ROM (bios.rom, 2K) | **required** | no | `Radio-86RK monitor ROM (bios.rom)`, 2048, `8f3d472203e550e9854dd79e1f44628635581ed0`, `bf1ceea5`, ideal |
| `radio86rk.bios16` | Radio-86RK 16K monitor ROM (rk86.16k, 2K) | optional | no | `Radio-86RK 16K monitor ROM (rk86.16k)`, 2048, `90d6af571049a7c8748eac03541e921eac3f70c5`, `fd8a4caf`, ideal |
| `radio86rk.chargen` | Radio-86RK character generator ROM (radio86.fnt, 1K) | **required** | no | `Radio-86RK character ROM (radio86.fnt)`, 1024, `8652787603bee9b4da204745e3b2aa07a4783dfc`, `7666bd5e`, ideal |
| `mikrosha.bios` | Mikrosha monitor ROM (mikrosha.rom, 2K) | optional | no | `Mikrosha monitor ROM (mikrosha.rom)`, 2048, `94b1baad0a419145939a891ff51f4324e8e4ddd2`, `86a83556`, ideal |
| `mikrosha.chargen` | Mikrosha character generator ROM (mikrosha.fnt, 2K) | optional | no | `Mikrosha character ROM (mikrosha.fnt)`, 2048, `b5bf9abc0fff75b1aba709a7f08b23d4a89bb04b`, `b315da1c`, ideal |
| `apogee.bios` | Apogey BK-01 monitor ROM (apogee.rom, 4K) | optional | no | `Apogey BK-01 monitor ROM (apogee.rom)`, 4096, `6a868371c7980f92c2fc9ced921517209f197375`, `a47383a7`, ideal |
| `apogee.chargen` | Apogey BK-01 character generator ROM (apogee.fnt, 2K) | optional | no | `Apogey BK-01 character ROM (apogee.fnt)`, 2048, `82c5aca63ada5e4533eb0516384aaa7b77a1f8e2`, `fe5867f0`, ideal |
| `partner.rom` | Partner 01.01 monitor and assembler ROM (partner.rom, 8K) | optional | no | `Partner 01.01 monitor ROM (partner.rom)`, 8192, `f9658d8055bf434240ec020d7892ea98cb5cbb76`, `be1eaa10`, ideal |
| `partner.basic` | Partner 01.01 BASIC ROM (basic.rom, 8K) | optional | no | `Partner 01.01 BASIC ROM (basic.rom)`, 8192, `2c431f487cffddaac8413efddfc0527ad595f03b`, `1e9be0ec`, ideal |
| `partner.chargen` | Partner 01.01 character generator ROM (partner.d25, 8K) | optional | no | `Partner 01.01 character ROM (partner.d25)`, 8192, `3d7b33901ef098a405d7ddad924ba9677f6a9b15`, `2705f726`, ideal |
| `partner.fdd` | Partner 01.01 floppy controller ROM (fdd.rom, 2K) | optional | no | `Partner 01.01 floppy ROM (fdd.rom)`, 2048, `76fc92298726fb2840f4c19d7edc860d1ed86356`, `8ca350b5`, ideal |
| `partner.mcpg` | Partner 01.01 colour board ROM (mcpg.rom, 2K) | optional | no | `Partner 01.01 colour board ROM (mcpg.rom)`, 2048, `6c252393ee73ed1a53d3e583547d86ab6718a533`, `3401225c`, ideal |

## Casio PV-2000 (`pv2000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pv2000.bios` | Casio PV-2000 BIOS (16K: hn613128pc64.bin) | **required** | no | `hn613128pc64.bin (MAME's pv2000 set)`, 16384, `94b5f54dd7bce321e377fdaaf592acd3870cf621`, `8f31f297`, ideal |

## Nascom (`nascom`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `nascom.chars` | Nascom character generator ROM (MCM6576P, 2K) | **required** | no | `Nascom character generator (MCM6576P)`, 2048, `be6e1cc80e7f95a032759f7df19a43c27ff93a52`, `33e92a04`, ideal |
| `nascom.graphics` | Nascom 2 graphics ROM (NasGRA, 2K) | **required** | no | `Nascom 2 graphics ROM (NasGRA)`, 2048, `d384297e9b02cbcb283c020da51b3032ff62b1ae`, `2bc09d32`, ideal |
| `nascom.basic` | Nascom 8K BASIC ROM | **required** | no | `Nascom 8K BASIC (Microsoft)`, 8192, `c41669c2b6d6dea808741a2738426d97bccc9b07`, `5cb5197b`, ideal |
| `nascom.nassys3` | Nascom 2 monitor ROM (Nas-Sys 3) | **required** | no | `Nas-Sys 3`, 2048, `d55dccec2d1da992a39c38b0b6d24e3809073513`, `6804e675`, ideal |
| `nascom.nasbugt4` | Nascom 1 monitor ROM (NasBug T4) | **required** | no | `NasBug T4`, 2048, `00218652927afc6360c57e77d6a4fd32d4e34566`, `f391df68`, ideal |
| `nascom.cpm32` | Nascom 2 CP/M boot ROM 3.2 | optional | no | `CP/M 2.2 boot, revision 3.2`, 2048, `d0958c231e5b121b6c4c97d03c76c207acf90f5a`, `724f03ba`, ideal |
| `nascom.cpm21` | Nascom 2 CP/M boot ROM 2.1 | optional | no | `CP/M 2.2 boot, revision 2.1`, 2048, `60c8335f24798f8de7ad48a4cd03e56a60d87b63`, `44b67ffc`, ideal |
| `nascom.nasdos` | NAS-DOS (4K) | optional | no | `NAS-DOS 1.4`, 4096, `1d063d04be5024f128bd589e6edc066e9a63fc1b`, `54a36f6d`, ideal |
| `nascom.zeap` | ZEAP 2.1 assembler (4K) | optional | no | `ZEAP 2.1`, 4096, `e6dff4c30eecc9a5557395088d1d83776b9b4514`, `87ce8f68`, ideal |
| `nascom.nasdis` | Debug and Nas-Dis (4K) | optional | no | `Super-Debug 3.1 and Nas-Dis`, 4096, `545466ab12bcf2ab613d6aff90946efa319bd943`, `b0dce113`, ideal |
| `nascom.naspen` | Naspen text editor (2K) | optional | no | `Naspen 1.0`, 2048, `6e69b3eb679f1b6c7363aa1b751f3b17aac284b1`, `279a100d`, ideal |
| `nascom.nasprint` | NAS-Print 80 (2K) | optional | no | `NAS-Print 80`, 2048, `9d4a912d7b4fda49690cb44ea317983cf12d6974`, `086aa1a9`, ideal |
| `nascom.sysex` | Sys-Ex (2K) | optional | no | `Sys-Ex`, 2048, `3e8b9dcd1f42db00a11f68cde2fbc43aa3498646`, `6c144399`, ideal |
| `nascom.nassys1` | Nascom 2 monitor ROM (Nas-Sys 1) | optional | no | `Nas-Sys 1`, 2048, `29da7d462ba3f569f70ed3ecd93b981f81c7adfa`, `b6300716`, ideal |
| `nascom.nassys3a` | Nascom 2 monitor ROM (Nas-Sys 3, AVC) | optional | no | `Nas-Sys 3 (AVC)`, 2048, `7bfb574c1f8ce0f460a53b9a6c11c711aabccbb8`, `39d24a05`, ideal |
| `nascom.nassys3n` | Nascom 2 monitor ROM (Nas-Sys 3, NET) | optional | no | `Nas-Sys 3 (NET)`, 2048, `dab81511925be36044b3e8b0ba26a0c717fe83ae`, `87ef62bb`, ideal |
| `nascom.nasbugt1` | Nascom 1 monitor ROM (NasBug T1) | optional | no | `NasBug T1`, 1024, `3f9a8632826003d6ea59d2418674d0fb09b83a4c`, `8ea07054`, ideal |
| `nascom.nasbugt2` | Nascom 1 monitor ROM (NasBug T2) | optional | no | `NasBug T2`, 1024, `485b20a560b587cf9bb4208ba203b12b3841689b`, `e371b58a`, ideal |
| `nascom.bbug` | Nascom 1 monitor ROM (B-Bug) | optional | no | `B-Bug`, 2048, `99ce4d771871b3d797cc465d6245c40e41acef3e`, `1b1a340d`, ideal |

## Exelvision EXL 100 / Exeltel (`exl100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `exl100.main` | EXL 100 TMS7020 internal ROM | **required** | no | `exl100in.bin`, 2048, `98a07297dcdacef41c793c197b6496dac1e8e744`, `049109a3`, ideal |
| `exl100.sub` | EXL 100 TMS7041 I/O processor internal ROM | **required** | no | `exl100_7041.bin`, 4096, `b71d545664a974d8ad39bdf600c5b9884c3efab6`, `38f6fc7a`, ideal |
| `exl100.exeltel.main` | Exeltel TMS7040 internal ROM | optional | no | `exeltel_7040.bin`, 4096, `442a852eb68ef78974733d169084752a131de23d`, `2792f02f`, ideal |
| `exl100.exeltel.sub` | Exeltel TMS7042 I/O processor internal ROM (rebuilt from the TMS7041 at load) | optional | no | `exeltel_7042.bin (address-swapped TMS7041 dump, un-swapped at load)`, 4096, `8452849df7eac8a89cf03ee98e2306047c1c4c38`, `a0163507`, acceptable<br>`exl100_7041.bin (good TMS7041, rebuilt as a TMS7042 at load)`, 4096, `b71d545664a974d8ad39bdf600c5b9884c3efab6`, `38f6fc7a`, acceptable |
| `exl100.exeltel.fr` | Exeltel French system ROM v1.4 | optional | no | `exeltel14.bin`, 65536, `2cb4c784fba3aec52770999bb99a9a303269bf89`, `52a80dd4`, ideal |
| `exl100.exeltel.es` | Exeltel Spanish system ROM (Amper) | optional | no | `amper.bin`, 65536, `3bff16542f8ac55b9841084ea38034132459facb`, `45af256c`, ideal |
| `exl100.speech` | Exeltel system speech ROM (TMS6100) | optional | no | `cm62312.bin`, 16384, `03863087a071b8f22d36a52d18243f1c33e17ff7`, `93b817de`, ideal |
| `exl100.exeldisk.200` | Exeldisk ROM 2.00 | optional | no | `exeldisk_200.rom`, 8192, `16926a7b370ed5df879a0f16c3afa339228de4eb`, `43c701f8`, ideal |
| `exl100.exeldisk.150` | Exeldisk ROM 1.50 | optional | no | `exeldisk_150.rom`, 8192, `c1020ef723b78bf186bd13e726ea2c4f13e303e5`, `e0546cf7`, ideal |
| `exl100.exeldisk.131` | Exeldisk ROM 1.31 | optional | no | `exeldisk_131.rom`, 8192, `4b69de67548d1f8492a9ad2b4675111a920d7fb2`, `704f1a6d`, ideal |
| `exl100.exeldisk.120` | Exeldisk ROM 1.20 | optional | no | `exeldisk_120.rom`, 8192, `52ae0530b035f7f3abb257193ac5a78e75130279`, `c40adb48`, ideal |
| `exl100.exelmemoire.16k` | CROS 1.5, the 16K Exelmemoire's ROM | optional | no | `exelmemoire_16k.rom`, 8192, `a7876519fad866b7611e03d1ec9abb25b70e590d`, `1d2c0759`, ideal |
| `exl100.exelmemoire.64k` | CROS 1.1, the 64K Exelmemoire's ROM | optional | no | `exelmemoire_64k.rom`, 8192, `413ba715e75a29fa4c2243683393c4f49bbb0a10`, `3ef11a05`, ideal |
| `exl100.basic` | ExelBASIC cartridge (32K), put in for a tape that is started | optional | no | `exelbasic.bin`, 32256, `96b02b357f647be250603367091055ae7b8b5cc0`, `1e92fe55`, ideal |

## Commodore CBM-II (`cbm2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cbm2.b128.basic_lo` | B128/CBM 610 BASIC, low 8K (901243-04a) | **required** | no | `b500_b128_901243-04a.u59`, 8192, `08d333208060ee2ce84d4532028d94f71c016b96`, `b0dcb56d`, ideal |
| `cbm2.b128.basic_hi` | B128/CBM 610 BASIC, high 8K (901242-04a) | **required** | no | `b500_b128_901242-04a.u60`, 8192, `7c6de17d46a3343dc597d9b9519cf63037b31908`, `de04ea4f`, ideal |
| `cbm2.b256.basic_lo` | B256/CBM 620 BASIC, low 8K (901241-03) | optional | no | `b500_b256_901241-03.u59`, 8192, `2d46be2cd89594b718cdd0a86d51b6f628343f42`, `5c1f3347`, ideal |
| `cbm2.b256.basic_hi` | B256/CBM 620 BASIC, high 8K (901240-03) | optional | no | `b500_b256_901240-03.u60`, 8192, `0d7f77746290afba8d0abeb87c9caab9a3ad89ce`, `72aa44e1`, ideal |
| `cbm2.kernal` | B-series KERNAL (901244-04a) | **required** | no | `b500_b128_901244-04a.u61`, 8192, `abb26418b9e1614a8f52bdeee0822d4a96071439`, `09a5667e`, ideal |
| `cbm2.char` | 80-column character generator (901237-01) | **required** | no | `b500_901237-01.u25`, 4096, `e63bf18da48e5a53c99ef127c1ae721333d1d102`, `1acf5098`, ideal |
| `cbm2.char_hp` | High-profile character generator (901232-01) | optional | no | `b128hp_901232-01.u25`, 4096, `e7f3cbc8e282f79a00c3e95d75c8d725ee3c6287`, `3a350bc3`, ideal |
| `cbm2.p500.basic_lo` | P500 BASIC, low 8K (901236-02) | optional | no | `p500_901236-02.u84`, 8192, `f50240407bade901144f7e9f489fa9c607834eca`, `c62ab16f`, ideal |
| `cbm2.p500.basic_hi` | P500 BASIC, high 8K (901235-02) | optional | no | `p500_901235-02.u83`, 8192, `1b9a55f12f8cf025754d8029cc5324b474c35841`, `20b7df33`, ideal |
| `cbm2.p500.kernal` | P500 KERNAL (901234-02) | optional | no | `p500_901234-02.u82`, 8192, `097197d4d08e0b82e0466a5f1fbd49a24f3d2523`, `f46bbd2b`, ideal |
| `cbm2.p500.char` | P500 character generator (901225-01) | optional | no | `p500_901225-01.u76`, 4096, `adc7c31e18c7c7413d54802ef2f4193da14711aa`, `ec4272ee`, ideal |

## CreatiVision and Laser 2001 (`crvision`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `crvision.bios` | CreatiVision BIOS | optional | no | `crvision_crvision.u20`, 2048, `5ac620c529e4965efb5560fe824854a44c983757`, `c3c590c6`, ideal |
| `crvision.funvision` | FunVision BIOS | optional | no | `crvision_fnvision_funboot.rom`, 2048, `c280b20c8074ba9abb4be4338b538361dfae517f`, `05602697`, ideal |
| `crvision.laser2001` | Laser 2001 BASIC | optional | no | `lasr2001_laser2001.rom`, 16384, `c12e098c14ac0724869053df2b63277a3e413802`, `4dc35c39`, ideal |
| `crvision.manager01` | Salora Manager 01 | optional | no | `manager_01`, 8192, `cd14ee74e787d24b76c166de484dae24206e219b`, `702f4cf5`, ideal |
| `crvision.manager23` | Salora Manager 23 | optional | no | `manager_23`, 8192, `467f5bcd62d0b4117c443e13373df8f3c45df7b2`, `46489d88`, ideal |

## X1 (`x1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `x1.ank` | Sharp X1 turbo 8 by 16 font | optional | no | `x1_ank.fnt`, 8192, `0d4e072cd6195a24a1a9b68f1d37500caa60e599`, `19689fbd`, ideal |
| `x1.font` | Sharp X1 font ROM | optional | no | `x1_fnt0808.x1`, 2048, `1c1a0d8c9f4c446ccd7470516b215ddca5052fb2`, `e3995a57`, ideal |
| `x1.x1` | Sharp X1 IPL | optional | no | `x1_ipl.x1`, 4096, `c4db9a6e99873808c8022afd1c50fef556a8b44d`, `7b28d9de`, ideal |
| `x1.turbo_font` | Sharp X1 turbo 8 by 8 font | optional | no | `x1turbo40_fnt0808_turbo.x1`, 2048, `06c0995adc7a6609d4272417fe3570ca43bd0454`, `84a47530`, ideal |
| `x1.x1turbo40` | Sharp X1 turbo model 40 IPL | optional | no | `x1turbo40_ipl.bin`, 32768, `646cc3fb5d2d24ff4caa5167b0892a4196e9f843`, `112f80a2`, ideal |
| `x1.kanji1` | Sharp X1 kanji1 ROM | optional | no | `x1turbo40_kanji1.rom`, 32768, `dad7ada1b70c45f1e9db11db273ef7b385ef4f17`, `5874f70b`, ideal |
| `x1.kanji2` | Sharp X1 kanji2 ROM | optional | no | `x1turbo40_kanji2.rom`, 32768, `103bbe459dc8da27a9400aa45b385255c18fcc75`, `e710628a`, ideal |
| `x1.kanji3` | Sharp X1 kanji3 ROM | optional | no | `x1turbo40_kanji3.rom`, 32768, `273f3329c70b332f6a49a3a95e906bbfe3e9f0a1`, `8cae13ae`, ideal |
| `x1.kanji4` | Sharp X1 kanji4 ROM | optional | no | `x1turbo40_kanji4.rom`, 32768, `d3fd24892bb1948c4697dedf5ff065ff3eaf7562`, `3e39de89`, ideal |
| `x1.x1turbo` | Sharp X1 turbo model 10 IPL | optional | no | `x1turbo_ipl.x1t`, 32768, `44620f57a25f0bcac2b57ca2b0f1ebad3bf305d3`, `2e8b767c`, ideal |

## MZ-80B (`mz80b`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mz80b.80b` | MZ-80B IPL | optional | no | `MZ-80B IPL`, 2048, `d2b8167cc77ad023a807198993cb5e7a94c9e19e`, `80beeec0`, ideal |
| `mz80b.80bcg` | MZ-80B font | optional | no | `MZ-80B font`, 2048, `99b206af5c9845995733d877e9e93e9681b982a8`, `0631efc3`, ideal |
| `mz80b.2000` | MZ-2000 IPL | optional | no | `MZ-2000 IPL`, 2048, `692814ffc2cf50fa8bf9e30c96ebe4a9ee536a86`, `d7ccf37f`, ideal |
| `mz80b.2000cg` | MZ-2000 and MZ-2200 font | optional | no | `MZ-2000 and MZ-2200 font`, 2048, `6adcdab9e4647429dd8deb73146264746b5eccda`, `6ae6ce8e`, ideal |
| `mz80b.2200` | MZ-2200 IPL | optional | no | `MZ-2200 IPL`, 2048, `6b1f0620945c5492475ea1694bd09a3fcf88549d`, `476801e8`, ideal |

## PC-88 (`pc88`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pc88.pc8001mk2` | NEC PC-8001mkII N80-BASIC | optional | no | `pc8001mk2_n80_2.rom`, 32768, `c12d34e42021110930fed45a8af98db52136f1fb`, `03cce7b6`, ideal |
| `pc88.dictionary` | NEC PC-8801MA dictionary | optional | no | `pc8801ma_ma_jisyo.rom`, 524288, `3665db538598abb45d9dfe636423e6728a812b12`, `a6108f4d`, ideal |
| `pc88.font` | NEC 8 by 8 font | optional | no | `pc8001_font.rom`, 2048, `84b90f69671d4b72e8f219e1fe7cd667e976cf7f`, `56653188`, ideal |
| `pc88.kanji` | NEC Level 1 kanji | optional | no | `pc8801_kanji1.rom`, 131072, `82e11a177af6a5091dd67f50a2f4bafda84d6556`, `6178bd43`, ideal |
| `pc88.pc8801mk2sr.n80` | NEC PC-8801mkII SR N-BASIC | optional | no | `pc8801mk2sr_mk2sr_n80.rom`, 32768, `5b922ed9de07d2a729bdf1da7b57c50ddf08809a`, `27e1857d`, ideal |
| `pc88.pc8801mk2sr.n88` | NEC PC-8801mkII SR N88-BASIC | optional | no | `pc8801mk2sr_mk2sr_n88.rom`, 32768, `3b31fc68fa7f47b21c1a1cb027b86b9e87afbfff`, `a0fc0473`, ideal |
| `pc88.pc8801mk2sr.bank0` | NEC PC-8801mkII SR bank 0 | optional | no | `pc8801mk2sr_mk2sr_n88_0.rom`, 8192, `d239c26ad7ac5efac6e947b0e9549b1534aa970d`, `710a63ec`, ideal |
| `pc88.pc8801mk2sr.bank1` | NEC PC-8801mkII SR bank 1 | optional | no | `pc8801mk2sr_n88_1.rom`, 8192, `8528eef7946edf6501a6ccb1f416b60c64efac7c`, `c0bd2aa6`, ideal |
| `pc88.pc8801mk2sr.bank2` | NEC PC-8801mkII SR bank 2 | optional | no | `pc8801mk2sr_n88_2.rom`, 8192, `b7c8bcea219b77d9cc3ee0efafe343cc307425d1`, `af2b6efa`, ideal |
| `pc88.pc8801mk2sr.bank3` | NEC PC-8801mkII SR bank 3 | optional | no | `pc8801mk2sr_n88_3.rom`, 8192, `efce0b51cab9f0da6cf68507757f1245a2867a72`, `7713c519`, ideal |
| `pc88.pc8801mk2sr.kanji2` | NEC PC-8801mkII SR kanji 2 | optional | no | `pc8801mk2sr_kanji2.rom`, 131072, `7e6591cd465cbb35d6d3446c5a83b46d30fafe95`, `154803cc`, ideal |
| `pc88.pc8801.n80` | NEC PC-8801 N-BASIC | optional | no | `pc8801_n80.rom`, 32768, `063609dd518c124a4fc9ba35d1bae35771666a34`, `5cb8b584`, ideal |
| `pc88.pc8801.n88` | NEC PC-8801 N88-BASIC | optional | no | `pc8801_n88.rom`, 32768, `3518193b8207bdebf22c1380c2db8c554baff329`, `ffd68be0`, ideal |
| `pc88.pc8801.bank0` | NEC PC-8801 bank 0 | optional | no | `pc8801_n88_0.rom`, 8192, `d1ae642aed4f0584eeb81ff50180db694e5101d4`, `61984bab`, ideal |
| `pc88.pc8001` | NEC PC-8001 N-BASIC 1.10 | optional | no | `pc8001_n80v110.rom`, 24576, `4603cdb7a3833e7feb257b29d8052c872369e713`, `1e02d93f`, ideal |
| `pc88.pc8801mh.n80` | NEC PC-8801MH N-BASIC | optional | no | `pc8801ma_ma_n80.rom`, 32768, `06dae1db384aa29d81c5b6ed587877e7128fcb35`, `8a2a1e17`, ideal |
| `pc88.pc8801mh.n88` | NEC PC-8801MH N88-BASIC | optional | no | `pc8801mh_mh_n88.rom`, 32768, `3e0aac76fb5d7edc99df26fa9f365fd991742a5d`, `64c5d162`, ideal |
| `pc88.pc8801mh.bank0` | NEC PC-8801MH bank 0 | optional | no | `pc8801mh_mh_n88_0.rom`, 8192, `5f38cafa8aab16338038c82267800446fd082e79`, `deb384fb`, ideal |
| `pc88.pc8801mh.bank1` | NEC PC-8801MH bank 1 | optional | no | `pc8801ma_ma_n88_1.rom`, 8192, `4ae4d37409ff99411a623da9f6a44192170a854e`, `7ad5d943`, ideal |
| `pc88.pc8801mh.bank2` | NEC PC-8801MH bank 2 | optional | no | `pc8801mh_mh_n88_2.rom`, 8192, `2a077ab444a4fd1470cafb06fd3a0f45420c39cc`, `6aa6b6d8`, ideal |
| `pc88.pc8801mh.bank3` | NEC PC-8801MH bank 3 | optional | no | `pc8801ma_ma_n88_3.rom`, 8192, `af452aed79b072c4d17985830b7c5dca64d4b412`, `692cbcd8`, ideal |
| `pc88.pc8801mh.kanji2` | NEC PC-8801MH kanji 2 | optional | no | `pc8801ma_ma_kanji2.rom`, 131072, `bcf96584e2ba362218b813be51ea21573d1a2a78`, `376eb677`, ideal |
| `pc88.pc8801mk2.n80` | NEC PC-8801mkII N-BASIC | optional | no | `pc8801mk2_m2_n80.rom`, 32768, `d8a1abb0df75936b3fc9d226ccdb664a9070ffb1`, `91d84b1a`, ideal |
| `pc88.pc8801mk2.n88` | NEC PC-8801mkII N88-BASIC | optional | no | `pc8801mk2_m2_n88.rom`, 32768, `ef1f067f819781d9fb2713836d195866f0f81501`, `f35169eb`, ideal |
| `pc88.pc8801mk2.bank0` | NEC PC-8801mkII bank 0 | optional | no | `pc8801mk2_m2_n88_0.rom`, 8192, `95a70af83b0637a5a0f05e31fb0452bb2cb68055`, `5eb7a8d0`, ideal |
| `pc88.pc8801mk2fr.n88` | NEC PC-8801mkII FR N88-BASIC | optional | no | `pc8801mk2fr_m2fr_n88.rom`, 32768, `696a480232bcf8c827c7aeea8329db5c44420d2a`, `b9daf1aa`, ideal |
| `pc88.pc8801mk2fr.bank1` | NEC PC-8801mkII FR bank 1 | optional | no | `pc8801mk2fr_m2fr_n88_1.rom`, 8192, `85ecd287fe72b56e54c8b01ea7492ca4a69a7470`, `e3e78a37`, ideal |
| `pc88.pc8801mk2fr.bank2` | NEC PC-8801mkII FR bank 2 | optional | no | `pc8801mk2fr_m2fr_n88_2.rom`, 8192, `fc4980762d3caa56964d0ae583424756f511d186`, `98c3a7b2`, ideal |
| `pc88.pc8801mk2fr.bank3` | NEC PC-8801mkII FR bank 3 | optional | no | `pc8801mk2fr_m2fr_n88_3.rom`, 8192, `a5a42d0b7caa84c3bc6e337c9f37874d82f9c14b`, `0ca08abd`, ideal |
| `pc88.pc8801mk2mr.n80` | NEC PC-8801mkII MR N-BASIC | optional | no | `pc8801mk2mr_m2mr_n80.rom`, 32768, `ebe9cf4cf57f1602c887f609a728267f8d953dce`, `f074b515`, ideal |
| `pc88.pc8801mk2mr.n88` | NEC PC-8801mkII MR N88-BASIC | optional | no | `pc8801mk2mr_m2mr_n88.rom`, 32768, `3c64090237152ee77c76e04d6f36bad7297bea93`, `69caa38e`, ideal |
| `pc88.pc8801mk2mr.bank2` | NEC PC-8801mkII MR bank 2 | optional | no | `pc8801mk2mr_m2mr_n88_2.rom`, 8192, `f13f14f3d62df61498a23f7eb624e1a646caea45`, `11176e0b`, ideal |
| `pc88.pc8801fa.n88` | NEC PC-8801FA N88-BASIC | optional | no | `pc8801fa_fa_n88.rom`, 32768, `9b1346d44044eeea921c4cce69b5dc49dbc0b7e9`, `73573432`, ideal |
| `pc88.pc8801fa.bank0` | NEC PC-8801FA bank 0 | optional | no | `pc8801fa_fa_n88_0.rom`, 8192, `5aedbc5916d67ef28767a2b942864765eea81bb8`, `a72697d7`, ideal |
| `pc88.pc8801fa.bank2` | NEC PC-8801FA bank 2 | optional | no | `pc8801fa_fa_n88_2.rom`, 8192, `e94278682ef9e9bbb82201f72c50382748dcea2a`, `6aee9a4e`, ideal |
| `pc88.rhythm` | NEC ym2608_ym2608_adpcm_rom.bin | optional | no | `ym2608_ym2608_adpcm_rom.bin`, 8192, `50b6c3e288eaa12ad275d4f323267bb72b0445df`, `23c9e0d8`, ideal |
| `pc88.disk` | NEC pc80s31_disk.rom | optional | no | `pc80s31_disk.rom`, 2048, `bb7103a0818850a039c67ff666a31ce49a8d516f`, `2158d307`, ideal |
| `pc88.fr_disk` | NEC pc80s31_mk2fr_disk.rom | optional | no | `pc80s31_mk2fr_disk.rom`, 2048, `80da2dee49d4307f00895a129a5cfeff00cf5321`, `2163b304`, ideal |
| `pc88.mr_disk` | NEC pc80s31k_m2mr_disk.rom | optional | no | `pc80s31k_m2mr_disk.rom`, 8192, `1492116f15c426f9796dc2bb6fcccf2656c0ca75`, `2447516b`, ideal |
| `pc88.ma_disk` | NEC pc80s31k_ma_disk.rom | optional | no | `pc80s31k_ma_disk.rom`, 8192, `79e9c0786a14142f7a83690bf41fb4f60c5c1004`, `a222ecf0`, ideal |

## Coleco Adam (`adam`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `adam.os7` | ColecoVision BIOS / Adam OS7 ROM (os7.u2, 8K) | **required** | no | `ColecoVision BIOS / OS7 (os7.u2)`, 8192, `45bedc4cbdeac66c7df59e9e599195c778d86a92`, `3aa93ef3`, ideal |
| `adam.master` | ADAMnet master 6801 ROM (master rev a 174b.u6, 2K) | **required** | no | `master rev a 174b.u6`, 2048, `0426e6eaf18c2be9fe08066570c214ab5951ee14`, `035a7a3d`, ideal |
| `adam.keyboard` | Adam keyboard 6801 ROM (keyboard.u2, 2K) | **required** | no | `keyboard.u2`, 2048, `83162ffc75847328a05429135b728a63efb05b93`, `ef204746`, ideal |
| `adam.ddp` | Adam Digital Data Pack 6801 ROM (tape rev a 8865.u24, 2K) | **required** | no | `tape rev a 8865.u24`, 2048, `b970f11e8f443fa130fba02ad1f60da51bf89673`, `6b9ea1cf`, ideal |
| `adam.fdc` | Adam disk controller 6803 ROM (adam disk u10 ad 31 rev a 09-27-84.u10, 4K) | **required** | no | `adam disk u10 ad 31 rev a`, 4096, `1cb68891c3af80e99efad7e309136ca37244f060`, `4b0b7143`, ideal |
| `adam.printer` | Adam daisy-wheel printer 6801 ROM (printer.u2, 2K) | **required** | no | `printer.u2`, 2048, `32b40679749ad0317c2c9ee9ca619fad6d850ce7`, `e8db783b`, ideal |
| `adam.wp_r80` | Adam SmartWRITER R80 boot ROM (wp_r80.rom, combined 32K dump; replaces ALF and EOS on the Z80 side) | optional | no | `wp_r80.rom`, 32768, `d4aec4efe1431e56fe52d83baf9118542c525255`, bad |
| `adam.alf1` | Adam ALF boot ROM 1 (alf @1 rev 57, 8K) | optional | no | `alf @1 rev 57 e3d5.u8`, 8192, `ebdafad6e268e7ed1674c1fb89607622748a5b36`, `565b364a`, ideal |
| `adam.alf2` | Adam ALF boot ROM 2 (alf @2 rev 57, 8K) | optional | no | `alf @2 rev 57 ae6a.u20`, 8192, `661cdf36d9699d6c21c5f9e205ebc41c707359dd`, `44a1cff4`, ideal |
| `adam.alf3` | Adam ALF boot ROM 3 (alf @3 rev 57, 8K) | optional | no | `alf @3 rev 57 8534.u21`, 8192, `d25d32ab6c8fafbc21b4b925b3e644fa26d111f7`, `77657b90`, ideal |
| `adam.eos` | Adam EOS 6 rev 57 ROM (eos 6 rev 57 08dd.u22, 16K) | optional | no | `eos 6 rev 57 08dd.u22`, 16384, `28c7616cd02e4286f9b4c1c4a8b8850832b49fcb`, `ef6403c5`, ideal |
| `adam.fdc.320ta` | Adam 320K DSDD controller ROM (320ta.u10, 4K) | optional | no | `320ta.u10`, 4096, `dde583e0d18ce4406e9ea44ab34d083e73ee30e2`, `dcd865b3`, ideal |
| `adam.fdc.dbl24` | Adam 320K controller ROM, DBL (dbl2-4.u10, 4K) | optional | no | `dbl2-4.u10`, 4096, `43d5710e4fb05f520e813869a049585b41ada86b`, `5df49f15`, ideal |
| `adam.fdc.pmhd` | Adam 320K controller ROM, PMHD (pmhdfdc.u10, 4K) | optional | no | `pmhdfdc.u10`, 4096, `bc8dd00dd5cde9500a4cd7dc1e4d74330184472a`, `fed4006c`, ideal |
| `adam.fdc.a720dipi` | Adam 720K 3.5" controller ROM, A720DIPI (4K) | optional | no | `a720dipi 7607 mmsg =c= 1988.u10`, 4096, `15b3aaebba38af84f6a1a6ccdf840ca3d58635da`, `5f248557`, ideal |
| `adam.fdc.fp720at` | Adam 720K 3.5" controller ROM, FastPack 720A(T) (4K) | optional | no | `fastpack 720a,t.u10`, 4096, `e593a89d7c6e7ea99e7ce376ffa2732d7b646d49`, `8f952c88`, ideal |
| `adam.fdc.mihddd` | Adam 1.44M 3.5" controller ROM, Micro Innovations HD-DD (4K) | optional | no | `1440k micro innovations hd-dd.u10`, 4096, `f6df22339c93dca938b65d0cbe23abcad89ec230`, `2efec8c0`, ideal |
| `adam.fdc.doug` | Adam disk controller ROM (doug, 4K) | optional | no | `adam_fdc_doug.u10`, 4096, `e40304cbb6b9f174d9f5762d920983c79c899b3e`, `2b2a9c6d`, ideal |

## FM-7 (`fm7`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `fm7.basic10` | Fujitsu FM-8 F-BASIC 1.0 | optional | no | `fm8_fbasic10.rom`, 31744, `f3fa8a6adb07224ad2a1def77d5dae9662de0867`, `e80ed96c`, ideal |
| `fm7.sub8` | Fujitsu FM-8 monitor | optional | no | `fm8_subsys_8.rom`, 10240, `9c52052087bf3a41b83d437a51d89b9fcfec2515`, `979f9046`, ideal |
| `fm7.bas8` | Fujitsu FM-8 BASIC boot | optional | no | `fm8_bootbas8.rom`, 512, `fee6fb9c52d22dd7108c68d08c74e2f3ebcb9e4d`, `8260267a`, ideal |
| `fm7.dos8` | Fujitsu FM-8 DOS boot | optional | no | `fm8_bootdos8.rom`, 512, `966538fa92c32fc15034576dc480cfa4a339384d`, `1ed5a506`, ideal |
| `fm7.basic300` | Fujitsu FM-7 F-BASIC 3.00 | optional | no | `fm7_fbasic300.rom`, 31744, `d7e3603b0a2442c7632dad45f9704d9ad71968f5`, `87c98494`, ideal |
| `fm7.basic302` | Fujitsu FM-NEW7 and FM-77AV F-BASIC 3.02 | optional | no | `fmnew7_fbasic302.rom`, 31744, `8d5f0cfe7e0d39bf2ab7e4c798a13004769c28b2`, `a96d19b6`, ideal |
| `fm7.boot_bas` | Fujitsu BASIC boot | optional | no | `fm7_boot_bas.rom`, 512, `53b63a301cba7e3030e79c59a4d4291eab6e64b0`, `c70f0c74`, ideal |
| `fm7.boot_dos` | Fujitsu FM-7 DOS boot | optional | no | `fm7_boot_dos_a.rom`, 512, `616c17155f84fb0e3731a31ef0eb0cbb664a5600`, `bf441864`, ideal |
| `fm7.new_dos` | Fujitsu FM-NEW7 DOS boot | optional | no | `fmnew7_boot_dos.rom`, 512, `037e5881bd3fed472a210ee894a6446965a8d2ef`, `198614ff`, ideal |
| `fm7.subsys_c` | Fujitsu display monitor C | optional | no | `fm7_subsys_c.rom`, 10240, `50b7283db6fe1342c6063fc94046283f4feddc1c`, `24cec93f`, ideal |
| `fm7.kanji` | Fujitsu Level 1 kanji | optional | no | `fm7_kanji.rom`, 131072, `bf52d22b119d54410dad4949b0687bb0edf3e143`, `62402ac9`, ideal |
| `fm7.initiate` | Fujitsu FM-77AV initiate | optional | no | `fm77av_initiate.rom`, 8192, `b65987e98a9564a82c85eadb86f0204eee5a5c93`, `785cb06c`, ideal |
| `fm7.subsys_a` | Fujitsu FM-77AV monitor A | optional | no | `fm77av_subsys_a.rom`, 8192, `038cb0b42aee9e933b20fccd6f19942e2f476c83`, `e8014fbb`, ideal |
| `fm7.subsys_b` | Fujitsu FM-77AV monitor B | optional | no | `fm77av_subsys_b.rom`, 8192, `0305bdd44e7d9b7b6a17675aff0a3330a08d21a8`, `9be69fac`, ideal |
| `fm7.subsyscg` | Fujitsu FM-77AV character generator | optional | no | `fm77av_subsyscg.rom`, 8192, `8ab466b1546d023ba54987790a79e9815d2b7bb2`, `e9f16c42`, ideal |

## Videoton TV-Computer (`tvc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tvc64.d3` | TVC 64 BASIC 1.2 upper ROM (D3, 8K) | optional | no | `tvc12_d3.64k`, 8192, `d9a1905cf55c532b3380c83158fb5254ee503829`, `71753d02`, ideal |
| `tvc64.d4` | TVC 64 BASIC 1.2 lower ROM (D4, 8K) | optional | no | `tvc12_d4.64k`, 8192, `c333318c1c6185aae2d3dfb86d55e3a4a3071a73`, `834ca9be`, ideal |
| `tvc64.d7` | TVC 64 boot/monitor ROM (D7, 8K) | optional | no | `tvc12_d7.64k`, 8192, `54b29c9ca9942f04620fbf3edab3b8e3cd21c194`, `1cbbeac6`, ideal |
| `tvc64p.d4` | TVC 64+ BASIC 2.2 upper ROM (D4, 8K) | optional | no | `tvc22_d4.64k`, 8192, `e5c8a6db506836a327d901387a8dc8c681a272db`, `ba6ad589`, ideal |
| `tvc64p.d6` | TVC 64+ BASIC 2.2 lower ROM (D6, 8K) | optional | no | `tvc22_d6.64k`, 8192, `bdc7eda5fd53f806dca8c4929ee498e8e59eb787`, `05ac3a34`, ideal |
| `tvc64p.d7` | TVC 64+ BASIC 2.2 boot/monitor ROM (D7, 8K) | optional | no | `tvc22_d7.64k`, 8192, `abf119cf947ea32defd08b29a8a25d75f6bd4987`, `05e1c3a8`, ideal |
| `tvc64p21.d4` | TVC 64+ BASIC 2.1 upper ROM (D4, 8K) | optional | no | `tvc21_d4.64k`, 8192, `c8ca8d5a4d092604de01e2cafc2a2dabe94e6380`, `b054c0b2`, ideal |
| `tvc64p21.d6` | TVC 64+ BASIC 2.1 lower ROM (D6, 8K) | optional | no | `tvc21_d6.64k`, 8192, `7b27a91504dd864170451949ada5f938d6532cae`, `f197ffce`, ideal |
| `tvc64p21.d7` | TVC 64+ BASIC 2.1 boot ROM (the 64+ set's D7, 8K) | optional | no | `tvc22_d7.64k`, 8192, `abf119cf947ea32defd08b29a8a25d75f6bd4987`, `05e1c3a8`, ideal |
| `tvc64pru.d4` | Russian TVC 64+ upper ROM (D4, 8K) | optional | no | `tvcru_d4.bin`, 8192, `665a1b8c80b6ad82090803621f0c73ef9243c7d4`, `bac5dd4f`, ideal |
| `tvc64pru.d6` | Russian TVC 64+ lower ROM (D6, 8K) | optional | no | `tvcru_d6.bin`, 8192, `9bebb6c8f03f9641bd35c9fd45ffc13a48e5c572`, `1e0fa0b8`, ideal |
| `tvc64pru.d7` | Russian TVC 64+ boot/monitor ROM (D7, 8K) | optional | no | `tvcru_d7.bin`, 8192, `c49662af9f6653347ead641e85777c3463cc161b`, `70cde756`, ideal |
| `tvc_hbf.vtdos11` | HBF VT-DOS 1.1 ROM (16K) | optional | no | `hbf.rom`, 16384, `96c4154c04086c537ae1272fe051a256d2f5be3f`, `ae34982b`, ideal |
| `tvc_hbf.upm` | HBF UPM ROM (16K) | optional | no | `d_tvcupm.128`, 16384, `f92df6074b07f5f19e8c96ff1315da0cfeec9f74`, `b3a567ad`, ideal |
| `tvc_hbf.vtdos12` | HBF VT-DOS 1.2 ROM (16K) | optional | no | `d_tvcdos.128`, 16384, `07bf39b633a564f98dd4b2e93bd889501b341550`, `2acf8477`, ideal |

## MZ-2500 (`mz2500`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mz2500.ipl` | MZ-2500 IPL ROM | optional | no | `mz2500_ipl.rom`, 32768, `ccb3cfdf461feea9db8d8d3a8815f7e345d274f7`, `7a659f20`, ideal |
| `mz2520.ipl` | MZ-2520 IPL ROM | optional | no | `mz2520_ipl2520.rom`, 32768, `faf71236b3ad82d30184adea951d43d10ced663d`, `0a126eb2`, ideal |
| `mz2500.kanji` | MZ-2500 kanji ROM | optional | no | `mz2500_kanji.rom`, 262144, `cc8fae0cd1736bc11c110e1c84d3f620c5e35b80`, `dd426767`, ideal |
| `mz2500.kanji2` | MZ-2500 kanji 2 ROM | optional | no | `mz2500_kanji2.rom`, 131072, `771c4d559b5241390215edee798f3bce169d418c`, `eaaf20c9`, ideal |
| `mz2500.dict` | MZ-2500 dictionary ROM | optional | no | `mz2500_dict.rom`, 262144, `19a5ba85055f048a84ed4e8d471aaff70fcf0374`, `aa957c2b`, ideal |
| `mz2500.phone` | MZ-2500 phone ROM | optional | no | `mz2500_phone.rom`, 16384, `2589f0c95028037a41ca32a8fd799c5f085dab51`, `8e49e4dc`, ideal |

## KC 85 (`kc85`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `kc85.caos22` | CAOS 2.2 (KC 85/2, E000 page) | optional | no | `kc85_2_caos__e0.852`, 8192, `568dd59bfad4c604ba36bc05b094fc598a642f85`, `48d5624c`, ideal |
| `kc85.hc900` | HC 900 CAOS (KC 85/2, E000 page) | optional | no | `kc85_2_hc900.852`, 8192, `242a777788c774c5f764313361b1e0a65139ab32`, `e6f4c0ab`, ideal |
| `kc85.caos31` | CAOS 3.1 (KC 85/3, E000 page) | optional | no | `kc85_3_caos__e0.853`, 8192, `efd002fc9146116936e6e6be0366d2afca33c1ab`, `639e4864`, ideal |
| `kc85.caos33` | CAOS 3.3 (KC 85/3, E000 page) | optional | no | `kc85_3_caos33.853`, 8192, `20447d27c9aa41a1c7a3d6ad0699edb06a207aa6`, `ca0fecad`, ideal |
| `kc85.caos34` | CAOS 3.4 (KC 85/3, E000 page) | optional | no | `kc85_3_caos34.853`, 8192, `ee9f8e7427b9225ae2cecbcfb625d629ab6a601d`, `d0245a3e`, ideal |
| `kc85.pi88ge` | OS PI/88 yellow/blue (KC 85/3, E000 page) | optional | no | `kc85_3_pi88_ge.853`, 8192, `b8373a44e4553197e3dd23008168d5214b878837`, `4bf0cfde`, ideal |
| `kc85.pi88sw` | OS PI/88 black/white (KC 85/3, E000 page) | optional | no | `kc85_3_pi88_sw.853`, 8192, `9b5c068f10ff34bc3253f5b51abad51c8da9dd5d`, `f7d2e8fc`, ideal |
| `kc85.pi88ws` | OS PI/88 white/blue (KC 85/3, E000 page) | optional | no | `kc85_3_pi88_ws.853`, 8192, `b8b6f606b76bce9fb7fcd61a14120e5e026b6b6e`, `9ef4efbf`, ideal |
| `kc85.basic` | BASIC ROM (KC 85/3 and KC 85/4, C000 page) | optional | no | `kc85_3_basic_c0.853 / kc85_4_basic_c0.854`, 8192, `c2e3af55c79e049e811607364f88c703b0285e2e`, `dfe34b08`, ideal |
| `kc85.caos42c` | CAOS 4.2 (KC 85/4, C000 page) | optional | no | `kc85_4_caos__c0.854`, 4096, `774fc2496a59b77c7c392eb5aa46420e7722797e`, `57d9ab02`, ideal |
| `kc85.caos42e` | CAOS 4.2 (KC 85/4, E000 page) | optional | no | `kc85_4_caos__e0.854`, 8192, `4300f7ff813c1fb2d5c928dbbf1c9e1fe52a9577`, `ee273933`, ideal |
| `kc85.caos41c` | CAOS 4.1 (KC 85/4, C000 page) | optional | no | `kc85_4_caos41c.854`, 4096, `acd998e3d9e8f592cd884aafc8ac4d291e40e097`, `c7e1c011`, ideal |
| `kc85.caos41e` | CAOS 4.1 (KC 85/4, E000 page) | optional | no | `kc85_4_caos41e.854`, 8192, `e19819fb477dcb742a13729a9bf5943d63abe863`, `60e045e5`, ideal |
| `kc85.basic855` | BASIC ROM (KC 85/5, 32K, four banks) | optional | no | `kc85_5_basic_c0.855`, 32768, `be2c68a5b461014c57e33a127c3ffb32b0ff2346`, `0ed9f8b0`, ideal |
| `kc85.caos44c` | CAOS 4.4 (KC 85/5, C000 page) | optional | no | `kc85_5_caos__c0.855`, 8192, `2cf8023ee71ca50b92f9f151b7519f59727d1c79`, `f56d5c18`, ideal |
| `kc85.caos44e` | CAOS 4.4 (KC 85/5, E000 page) | optional | no | `kc85_5_caos__e0.855`, 8192, `53ba4394d96e287ff8af01322af1e9879d4e77c4`, `1dbc2e6d`, ideal |
| `kc85.caos43c` | CAOS 4.3 (KC 85/5, C000 page) | optional | no | `kc85_5_caos43c.855`, 8192, `5342be5104206d15e7471b094c7749a8a3d708ad`, `2f0f9eaa`, ideal |
| `kc85.caos43e` | CAOS 4.3 (KC 85/5, E000 page) | optional | no | `kc85_5_caos43e.855`, 8192, `521ac2fbded4148220f8af2d5a5ab99634364079`, `b66fc6c3`, ideal |
| `kc85.d004` | D004 floppy disk interface ROM (d004v20.bin) | optional | no | `kc_d004_d004v20.bin`, 8192, `66f476de78fb474d9ac61c6eaffce3354fd66776`, `4f3494f1`, ideal |

## Fujitsu FM-11 (`fm11`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `fm11.boot6809` | FM-11 boot ROM of the 6809 card | **required** | no | `FM-11 boot ROM of the 6809 card`, 4096, `4aa30314994c256d37ee01d11ec2bf4df3bc8cde`, `447caa6f`, ideal |
| `fm11.boot8088` | FM-11 boot ROM of the 8088 card | **required** | no | `FM-11 boot ROM of the 8088 card`, 4096, `f9bd95b3b8184d0e04fba9b50f273dbb8823be77`, `d13096a6`, ideal |
| `fm11.subsys` | FM-11 display ROM | **required** | no | `FM-11 display ROM`, 16384, `cd508e3e8f79737afb4384ea4b278eddf0ce935d`, `436c0618`, ideal |
| `fm11.subsys_e` | FM-11AD2 display ROM extension | **required** | no | `FM-11AD2 display ROM extension`, 4096, `86a275c27bc99985bef7a51bdab2e47d68e31c6c`, `31d838aa`, ideal |
| `fm11.font` | FM-11 characters | **required** | no | `FM-11 characters`, 8192, `63e161635b137568709d7201d5b8cb092e094246`, `ec647fb7`, ideal |
| `fm11.kanji` | FM-11 level 1 kanji | optional | no | `FM-11 level 1 kanji`, 131072, `bf52d22b119d54410dad4949b0687bb0edf3e143`, `62402ac9`, ideal |

## Amiga (`amiga`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `amiga.kick12` | Kickstart 1.2 (33.180) | optional | no | `315093-01`, 262144, `11f9e62cf299f72184835b7b2a70a16333fc0d88`, `a6ce1636`, ideal |
| `amiga.kick13` | Kickstart 1.3 (34.5) | optional | no | `315093-02`, 262144, `891e9a547772fe0c6c19b610baf8bc4ea7fcb785`, `c4f0f55f`, ideal |
| `amiga.kick204` | Kickstart 2.04 (37.175) | optional | no | `390979-01`, 524288, `c5839f5cb98a7a8947065c3ed2f14f5f42e334a1`, `c3bdb240`, ideal |
| `amiga.kick205_299` | Kickstart 2.05 (37.299) | optional | no | `391388-01`, 524288, `87508de834dc7eb47359cede72d2e3c8a2e5d8db`, `83028fb5`, ideal |
| `amiga.kick205_300` | Kickstart 2.05 (37.300) | optional | no | `391304-01`, 524288, `f72d89148dac39c696e30b10859ebc859226637b`, `64466c2a`, ideal |
| `amiga.kick205_350` | Kickstart 2.05 (37.350) | optional | no | `391304-02`, 524288, `02843c4253bbd29aba535b0aa3bd9a85034ecde4`, `43b0df7b`, ideal |
| `amiga.kick31` | Kickstart 3.1 (40.63) | optional | no | `kick40063`, 524288, `3b7f1493b27e212830f989f26ca76c02049f09ca`, `fc24ae0d`, ideal |
| `amiga.kick30_a1200` | Kickstart 3.0 (39.106), A1200 | optional | no | `kick39106.A1200`, 524288, `70033828182fffc7ed106e5373a8b89dda76faa5`, `6c9b07d2`, ideal |
| `amiga.kick30_a1200_hi` | Kickstart 3.0 (39.106), A1200, high chip | optional | no | `391523-01 (U6A), 391524-01 (U6B)`, 262144, `999eb81c65dfd07a71ee19315d99c7eb858ab186`, `c742a412`, ideal |
| `amiga.kick30_a1200_lo` | Kickstart 3.0 (39.106), A1200, low chip | optional | no | `391523-01 (U6A), 391524-01 (U6B)`, 262144, `3341108d3a402882b5ef9d3b242cbf3c8ab1a3e9`, `d55c6ec6`, ideal |
| `amiga.kick31_a1200` | Kickstart 3.1 (40.68), A1200 | optional | no | `kick40068.A1200`, 524288, `e21545723fe8374e91342617604f1b3d703094f1`, `1483a091`, ideal |
| `amiga.kick31_a1200_hi` | Kickstart 3.1 (40.68), A1200, high chip | optional | no | `391773-01 (U6A), 391774-01 (U6B)`, 262144, `b8800f5f909298109ea69690b1b8523fa22ddb37`, `08dbf275`, ideal |
| `amiga.kick31_a1200_lo` | Kickstart 3.1 (40.68), A1200, low chip | optional | no | `391773-01 (U6A), 391774-01 (U6B)`, 262144, `90e331be1970b0e53f53a9b0390b51b59b3869c2`, `16c07bf8`, ideal |
| `amiga.kick30_a4000` | Kickstart 3.0 (39.106), A4000 | optional | no | `kick39106.A4000`, 524288, `f0b4e9e29e12218c2d5bd7020e4e785297d91fd7`, `9e6ac152`, ideal |
| `amiga.kick30_a4000_hi` | Kickstart 3.0 (39.106), A4000, high chip | optional | no | `391513-02 (U175), 391514-02 (U176)`, 262144, `196e9f3f9cad934e181c07da33083b1f0a3c702f`, `36f64dd0`, ideal |
| `amiga.kick30_a4000_lo` | Kickstart 3.0 (39.106), A4000, low chip | optional | no | `391513-02 (U175), 391514-02 (U176)`, 262144, `42fbed3453d1f11ccbde89a9826f2d1175cca5cc`, `17266a55`, ideal |
| `amiga.kick31_a4000` | Kickstart 3.1 (40.68), A4000 | optional | no | `kick40068.A4000`, 524288, `5fe04842d04a489720f0f4bb0e46948199406f49`, `d6bae334`, ideal |
| `amiga.kick31_a4000_hi` | Kickstart 3.1 (40.68), A4000, high chip | optional | no | `kick40068 (U175, U176)`, 262144, `24e52b5efc02049517387ab7b1a1475fc540350e`, `b2af34f8`, ideal |
| `amiga.kick31_a4000_lo` | Kickstart 3.1 (40.68), A4000, low chip | optional | no | `kick40068 (U175, U176)`, 262144, `313c7cbda5779e56f19a41d34e760f517626d882`, `e65636a3`, ideal |
| `amiga.kick14_a3000` | Boot ROM 1.4 (36.16), A3000: Kickstart from a disk | optional | no | `390629-02, 390630-02`, 524288, `f76316bf36dff14b20fa349ed02e4b11dd932b07`, `bc0ec13f`, ideal |
| `amiga.kick14_a3000_hi` | Boot ROM 1.4 (36.16), A3000: Kickstart from a disk, high chip | optional | no | `390629-02 (U182), 390630-02 (U183)`, 262144, `d1713d7f31474a5948e6d488e33686061cf3d1e2`, `58327536`, ideal |
| `amiga.kick14_a3000_lo` | Boot ROM 1.4 (36.16), A3000: Kickstart from a disk, low chip | optional | no | `390629-02 (U182), 390630-02 (U183)`, 262144, `c05c9c52d014c66f9019152b3f2a2adc2c678794`, `fe2f7fb9`, ideal |
| `amiga.kick204_a3000` | Kickstart 2.04 (37.175), A3000 | optional | no | `390629-03, 390630-03`, 524288, `d82ebb59afc53540ddf2d7187ecf239b7ea91590`, `234a7233`, ideal |
| `amiga.kick204_a3000_hi` | Kickstart 2.04 (37.175), A3000, high chip | optional | no | `390629-03 (U182), 390630-03 (U183)`, 262144, `83bab8e95d378b55b0c6ae6561385a96f638598f`, `a245dbdf`, ideal |
| `amiga.kick204_a3000_lo` | Kickstart 2.04 (37.175), A3000, low chip | optional | no | `390629-03 (U182), 390630-03 (U183)`, 262144, `48f14b31279da6757848df6feb5318818f8f576c`, `7db1332b`, ideal |
| `amiga.kick31_a3000` | Kickstart 3.1 (40.68), A3000 | optional | no | `kick40068.A3000`, 524288, `f8e210d72b4c4853e0c9b85d223ba20e3d1b36ee`, `efb239cc`, ideal |
| `amiga.kick31_a3000_hi` | Kickstart 3.1 (40.68), A3000, high chip | optional | no | `kick31 (U182, U183)`, 262144, `6763a2258ec493f7408cf663110dae9a17803ad1`, `286b9a0d`, ideal |
| `amiga.kick31_a3000_lo` | Kickstart 3.1 (40.68), A3000, low chip | optional | no | `kick31 (U182, U183)`, 262144, `5f02e97b48ebbba87d516a56b0400c6fc3434d8d`, `0b8cde6a`, ideal |
| `amiga.cd32` | Kickstart 3.1 (40.60) and the CD32 ROM | optional | no | `391640-03`, 1048576, `06807db3181637455f4d46582d9972afec8956d9`, `d3837ae4`, ideal |
| `amiga.cdtv` | CDTV extended ROM 1.0 (cdtv.device 35.9) | optional | no | `391008-01, 391009-01`, 262144, `7ba40ffa17e500ed9fed041f3424bd81d9c907be`, `42baa124`, ideal |
| `amiga.cdtv_hi` | CDTV extended ROM 1.0, even bytes | optional | no | `391008-01`, 131072, `277a1778924496353ffe56be68063d2a334360e4`, `791cb14b`, ideal |
| `amiga.cdtv_lo` | CDTV extended ROM 1.0, odd bytes | optional | no | `391009-01`, 131072, `41b06d1679c6e6933c3378b7626025f7641ebc5c`, `accbbc2e`, ideal |
| `amiga.a570` | A570 CD drive ROM (CDTV extended ROM 2.30) | optional | no | `CDTV extended ROM 2.30`, 262144, `ed7e461d1fff3cda321631ae42b80e3cd4fa5ebb`, `30b54232`, ideal |
| `amiga.a570_hi` | A570 CD drive ROM 2.30, even bytes | optional | no | `2.30 U34`, 131072, `549460542269e41036018402e1f6b855fd89092b`, `48e4d74f`, ideal |
| `amiga.a570_lo` | A570 CD drive ROM 2.30, odd bytes | optional | no | `2.30 U35`, 131072, `03df800f032046fd892f6e7eec08b76d33981e8c`, `8a54f362`, ideal |
| `amiga.a1000_boot` | Amiga 1000 boot ROM | optional | no | `252179-01, 252180-01`, 65536, `ba93b8b85ca0d83a68225cc33b95050d72d2fdd7`, `0b1ad2d0`, ideal<br>`8 KB dump`, 8192, `c87f9fada4ee4e69f3cca0c36193be822b9f5fe6`, `62f11c04`, ideal |
| `amiga.a1000_boot_hi` | Amiga 1000 boot ROM, even bytes | optional | no | `252179-01`, 32768, `2155b4887f064c5e01e0a2ebb4a0cc2a3e88d9e8`, `76bd46ec`, ideal |
| `amiga.a1000_boot_lo` | Amiga 1000 boot ROM, odd bytes | optional | no | `252180-01`, 32768, `2c307d02f10ad332a479b50767fd0463efc2844b`, `dd516b6d`, ideal |
| `amiga.action_replay3` | Action Replay MK III ROM | optional | no | `3.17`, 262144, `0439d6ccc2a0e5c2e83fcf2389dc4d4a440a4c62`, `009f7768`, ideal<br>`3.09`, 262144, `3209f58954b73c1b9ab708fd581573d76027d26a`, `2c76df24`, ideal |
| `amiga.action_replay2` | Action Replay MK II ROM | optional | no | `2.14`, 131072, `14b1f5a69efb6f4e2331970e6ca0f33c0f04ac91`, `1bb3d0a8`, ideal<br>`2.12`, 131072, `76c2900457badf22b742f0af48b78937e8b67694`, `d29bdd86`, ideal<br>`2.05`, 131072, `9df22b1d3285b522c223697c83d144d04e961a4a`, `4051eef8`, ideal |
| `amiga.whdload` | WHDLoad (C/WHDLoad), for WHDLoad packs | optional | no | `WHDLoad 20.1`, 162674, `72a7099df38d6decef6d7daab8f06fe8ab438d1f`, `1654051a`, ideal |
| `amiga.whdload_rtb12` | Kickstart 1.2 relocation table for WHDLoad (skick346) | optional | no | `kick33180.A500.RTB`, 3882, `1d1c557f4a0f5ea88aeb96d68b09f41990340f70`, `c61d5663`, ideal |
| `amiga.whdload_rtb13` | Kickstart 1.3 relocation table for WHDLoad (skick346) | optional | no | `kick34005.A500.RTB`, 4020, `209c109855f94c935439b60950d049527d2f2484`, `ae7a9ac7`, ideal |
| `amiga.whdload_rtb31` | Kickstart 3.1 relocation table for WHDLoad (skick346) | optional | no | `kick40063.A600.RTB`, 5000, `ca2d6e1e2b4883929447a05e29418533723a419c`, `71180c7f`, ideal |
| `amiga.whdload_rtb31_a1200` | Kickstart 3.1 (A1200) relocation table for WHDLoad (skick346) | optional | no | `kick40068.A1200.RTB`, 5008, `1ad1b55e7226bd5cd66def8370a69f19244da796`, `cf631e0b`, ideal |

## PC-6001 (`pc6001`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pc6001.disk` | NEC PC-80S31K disk unit | optional | no | `pc80s31k_m2mr_disk.rom`, 8192, `1492116f15c426f9796dc2bb6fcccf2656c0ca75`, `2447516b`, ideal<br>`pc80s31k_ma_disk.rom`, 8192, `79e9c0786a14142f7a83690bf41fb4f60c5c1004`, `a222ecf0`, ideal |
| `pc6001.pc6001a_basicrom.60a` | PC-6001A Trek BASIC | optional | no | `pc6001a_basicrom.60a`, 16384, `c82e30050a837e5c8ffec3e0c8e3702447ffd69c`, `fa8e88d9`, ideal |
| `pc6001.pc6001a_cgrom60.60a` | PC-6001A Trek N60 character generator | optional | no | `pc6001a_cgrom60.60a`, 4096, `9454d6e2066abcbd051bad9a29a5ca27b12ec897`, `49c21d08`, ideal |
| `pc6001.pc6001mk2sr_cgrom68.64` | PC-6001mkIISR SR character generator | optional | no | `pc6001mk2sr_cgrom68.64`, 16384, `5f80d62a95331dc39b2fb448a380fd10083947eb`, `73bc3256`, ideal |
| `pc6001.pc6001mk2sr_systemrom1.64` | PC-6001mkIISR system ROM 1 | optional | no | `pc6001mk2sr_systemrom1.64`, 65536, `dd48b1eee60aa34780f153359f5da7f590f8dff4`, `b6fc2db2`, ideal |
| `pc6001.pc6001mk2sr_systemrom2.64` | PC-6001mkIISR system ROM 2 | optional | no | `pc6001mk2sr_systemrom2.64`, 65536, `3a19855d290fd4ac04e6066fe4a80ecd81dc8dd7`, `55a62a1d`, ideal |
| `pc6001.pc6001mk2_basicrom.62` | PC-6001mkII BASIC | optional | no | `pc6001mk2_basicrom.62`, 32768, `fbf195ba74a3b0f80b5a756befc96c61c2094182`, `950ac401`, ideal |
| `pc6001.pc6001mk2_cgrom60.62` | PC-6001mkII N60 character generator | optional | no | `pc6001mk2_cgrom60.62`, 8192, `53d8ae9599306ff23bf95208d2f6cc8fed3fc39f`, `81eb5d95`, ideal |
| `pc6001.pc6001mk2_cgrom60m.62` | PC-6001mkII N60m character generator | optional | no | `pc6001mk2_cgrom60m.62`, 8192, `f3b6c63e83a17d80dde63c6e4d86adbc26f84f79`, `3ce48c33`, ideal |
| `pc6001.pc6001mk2_kanjirom.62` | PC-6001mkII kanji | optional | no | `pc6001mk2_kanjirom.62`, 32768, `4c9f30f0a2ebbe70aa8e697f94eac74d8241cadd`, `20c8f3eb`, ideal |
| `pc6001.pc6001mk2_voicerom.62` | PC-6001mkII voice | optional | no | `pc6001mk2_voicerom.62`, 16384, `1a2d18f52ef19dc93da3d65f19d3abbd585628af`, `49b4f917`, ideal |
| `pc6001.pc6001_basicrom.60` | PC-6001 BASIC | optional | no | `pc6001_basicrom.60`, 16384, `c622fefda3cdc2b87a270138f24c05828b5c41d2`, `54c03109`, ideal |
| `pc6001.pc6001_cgrom60.60` | PC-6001 N60 character generator | optional | no | `pc6001_cgrom60.60`, 4096, `9570495b10af5b1785802681be94b0ea216a1e26`, `b0142d32`, ideal |
| `pc6001.pc6001_upd8049.ic17` | PC-6001 controller (damaged dump, for debugging) | optional | no | `pc6001_upd8049.ic17`, 2048, `ea739be6178c0f2ef48a3a33a3f2a3438ed2ca61`, `6682ec41`, ideal |
| `pc6001.pc6601sr_basicrom.68` | PC-6601SR BASIC | optional | no | `pc6601sr_basicrom.68`, 32768, `e9977fc13f65f009f03d0340b1f1eb9a3e586739`, `516b1be3`, ideal |
| `pc6001.pc6601sr_cgrom60.68` | PC-6601SR N60 character generator | optional | no | `pc6601sr_cgrom60.68`, 8192, `361836f9758d6d9b5133c9dc7860a7c74f9cf596`, `331473a9`, ideal |
| `pc6001.pc6601sr_cgrom66.68` | PC-6601SR N66 character generator | optional | no | `pc6601sr_cgrom66.68`, 8192, `6fb32a4332b26aba2f28c3d8872cac5606be3998`, `03ba2cf1`, ideal |
| `pc6001.pc6601sr_cgrom68.68` | PC-6601SR SR character generator | optional | no | `pc6601sr_cgrom68.68`, 16384, `5f80d62a95331dc39b2fb448a380fd10083947eb`, `73bc3256`, ideal |
| `pc6001.pc6601sr_d8049hc-016.bin` | PC-6601SR keyboard controller (used by all models) | optional | no | `pc6601sr_d8049hc-016.bin`, 2048, `761397cbd812623367ef1df5561c6dddb7ebdab7`, `65394e8d`, ideal |
| `pc6001.pc6601sr_sysrom2.68` | PC-6601SR secondary system ROM | optional | no | `pc6601sr_sysrom2.68`, 8192, `061f3e7d6c85a560846856feb55fdc0a1f561548`, `07318218`, ideal |
| `pc6001.pc6601sr_systemrom1.68` | PC-6601SR system ROM 1 | optional | no | `pc6601sr_systemrom1.68`, 65536, `dd48b1eee60aa34780f153359f5da7f590f8dff4`, `b6fc2db2`, ideal |
| `pc6001.pc6601sr_systemrom2.68` | PC-6601SR system ROM 2 | optional | no | `pc6601sr_systemrom2.68`, 65536, `3a19855d290fd4ac04e6066fe4a80ecd81dc8dd7`, `55a62a1d`, ideal |
| `pc6001.pc6601sr_voicerom.68` | PC-6601SR voice | optional | no | `pc6601sr_voicerom.68`, 16384, `f887e95e29d071df8329168b48c07b78e492c837`, `37ff3829`, ideal |
| `pc6001.pc6601_basicrom.66` | PC-6601 BASIC | optional | no | `pc6601_basicrom.66`, 32768, `9240bb6b97fe06f5f07b5d65541c4d2f8758cc2a`, `c0b01772`, ideal |
| `pc6001.pc6601_cgrom60.66` | PC-6601 N60 character generator | optional | no | `pc6601_cgrom60.66`, 8192, `a56d76f5cbdbcdb8759abe601eab68f01b0a8fe8`, `d2434f29`, ideal |
| `pc6001.pc6601_cgrom66.66` | PC-6601 N66 character generator | optional | no | `pc6601_cgrom66.66`, 8192, `f3b6c63e83a17d80dde63c6e4d86adbc26f84f79`, `3ce48c33`, ideal |
| `pc6001.pc6601_kanjirom.66` | PC-6601 kanji | optional | no | `pc6601_kanjirom.66`, 32768, `4c9f30f0a2ebbe70aa8e697f94eac74d8241cadd`, `20c8f3eb`, ideal |
| `pc6001.pc6601_voicerom.66` | PC-6601 voice | optional | no | `pc6601_voicerom.66`, 16384, `6a93bd7723ef67f461394530a9feee57c8caf7b7`, `91d078c1`, ideal |

## Microtan 65 (`microtan`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `microtan.tanbug23` | TANBUG V2.3 (MT0016 Iss 1) | **required** | no | `mt65_tanbug23.k3`, 2048, `de277e942eefa11a9a6defe3d7d03071d5100b68`, `7f29845d`, ideal |
| `microtan.tanbug23p.f800` | TANBUG V2.3 patched, first half | optional | no | `mt65_tanbug_2.rom`, 1024, `c8fb3d33ce2beaf624dc75ec57d34c216b086274`, `7e215313`, ideal |
| `microtan.tanbug23p.fc00` | TANBUG V2.3 patched, second half | optional | no | `mt65_tanbug.rom`, 1024, `c7fe4c174523aaaab30be7a8c9baf2bc08b33968`, `c8221d9e`, ideal |
| `microtan.tanbug31` | TANBUG V3.1 (TANDOS) | optional | no | `mt65_tanbug31.k3`, 2048, `55fe645363cd5f2015a537be6f7a00de33d1bea5`, `5943e427`, ideal |
| `microtan.tanbug3b` | TANBUG V3B (MPVDU) | optional | no | `mt65_tanbug3b.k3`, 2048, `b37cddf97b6324ab0647479b5b013a9b3d47ddda`, `5b49f861`, ideal |
| `microtan.tugbug11` | TUGBUG V1.1 (VID8082) | optional | no | `mt65_tugbug11.k3`, 2048, `9e56fbd6c07b1dc5c10e7b574a5ea26405781a3d`, `23b02439`, ideal |
| `microtan.micron.tanbug1.g2` | Micron TANBUG V1, low nibbles | optional | no | `micron_tanbug1.g2`, 1024, `c1a020d86830ee475ee75c847e98f7a02d467659`, `6f45aaca`, ideal |
| `microtan.micron.tanbug1.h2` | Micron TANBUG V1, high nibbles | optional | no | `micron_tanbug1.h2`, 1024, `49784749599255458ba5513d8c2fc58c4df39515`, `1ccd6b8f`, ideal |
| `microtan.charset` | Character generator (DM8678) | **required** | no | `mt65_charset.rom`, 2048, `a3a2f74149107f8b8f35b15069c71f3aa843d12f`, `3b3c5360`, ideal<br>`spinveti_charset.rom`, 2048, `a3a2f74149107f8b8f35b15069c71f3aa843d12f`, `3b3c5360`, ideal |
| `microtan.mt009.rom` | MT009 ASCII keyboard monitor ROM | optional | no | `microtan_kbd_mt009_ascii_v1.bin`, 2048, `89dcc0712745ed9ba876a78eefd55e9a54fc4fad`, `17a03a82`, ideal |
| `microtan.tanex.basl` | TANEX Microsoft BASIC, C000-CFFF | **required** | no | `tanbus_tanex_basl.j2`, 4096, `15a98941a672ff16242cc73f1dcf1d81fccd8910`, `3e09d384`, ideal |
| `microtan.tanex.basm` | TANEX Microsoft BASIC, D000-DFFF | **required** | no | `tanbus_tanex_basm.h2`, 4096, `c6fea4d65b7c52f43aa1589cace9467349a0f290`, `75105113`, ideal |
| `microtan.tanex.bash` | TANEX Microsoft BASIC, E000-E7FF | **required** | no | `tanbus_tanex_bash.d3`, 2048, `7e1bca84bab79d94a4ab8554d23e2bc28ccd0384`, `ee6e8412`, ideal |
| `microtan.tanex.toolkit` | TANEX Toolkit, E800-EFFF | **required** | no | `tanbus_tanex_toolkit.e2`, 2048, `f41895df4a733dddfaf1c89ecff5040addcab804`, `bd87fd34`, ideal |
| `microtan.tanex.xbug` | XBUG monitor, F000-F7FF | **required** | no | `tanbus_tanex_xbug.g2`, 2048, `9f2626e09e7604ae6e8aa55c4f3a8ace3667348b`, `4a875dda`, ideal |
| `microtan.tanex.fforth.j2` | Microtanic FORTH, C000-CFFF | optional | no | `tanbus_tanex_fforth.j2`, 4096, `3201c90d8183e49b8ca683dcc383278b31683297`, `18c8e389`, ideal |
| `microtan.tanex.fforth.h2` | Microtanic FORTH, D000-DFFF | optional | no | `tanbus_tanex_fforth.h2`, 4096, `b82900f40de52beb5a4ea12abb8eaaf55665cf01`, `b1869543`, ideal |
| `microtan.tanex.assem12` | 2-Pass Assembler, C000-CFFF | optional | no | `tanbus_tanex_assem12.j2`, 4096, `8832964eb647b5bf3fe954e52218ed27cf885667`, `5d0cf5ec`, ideal |
| `microtan.tanex.hrgtkt` | HRG Toolkit (TANHRG), E800-EFFF | optional | no | `tanbus_tanex_hrgtkt.e2`, 2048, `544c2a3d58f07dfaa90f022f059129d6b8b659d6`, `592c13de`, ideal |
| `microtan.tanex.vdutkt` | Video 80/82 Toolkit (VID8082), E800-EFFF | optional | no | `tanbus_tanex_vdutkt.e2`, 2048, `38d99c23966b69440c8498c342a1486741f4d817`, `068cbb9e`, ideal |
| `microtan.tanex.pgmtkt` | PGM Toolkit (TUGPGM), E800-EFFF | optional | no | `tanbus_tanex_pgmtkt.e2`, 2048, `93d205ffb07a339f801b9aa9469e069de321c41c`, `340f6ddd`, ideal |
| `microtan.spinv.ic20` | Space Invasion (ETI) ROM | optional | no | `spinveti_spaceinv.ic20`, 2048, `464be4082bd60d825c0c1e7ae033d7ab095c8e70`, `c0b074e0`, ideal |

## Ohio Scientific Superboard II (`osi`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `osi.basus01` | sb2m600b_basus01.u9 | **required** | no | `sb2m600b_basus01.u9`, 2048, `b41bf24b4470b6e969d32fe48d604637276f846e`, `f4f5dec0`, ideal |
| `osi.basus02` | sb2m600b_basus02.u10 | **required** | no | `sb2m600b_basus02.u10`, 2048, `1397f0dc170c16c8e0c7d02e63099e986e86385b`, `0039ef6a`, ideal |
| `osi.basus03` | sb2m600b_basus03.u11 | optional | no | `sb2m600b_basus03.u11`, 2048, `f5e8ee93a5e0656657d0cc60ef44e8a24b8b0a80`, `ca25f8c1`, ideal |
| `osi.basic3` | sb2m600b_basic3.rom | optional | no | `sb2m600b_basic3.rom`, 2048, `11407eb24d1ba7afb889b7677c987e8be1a61aab`, `ac37d575`, ideal |
| `osi.basus04` | sb2m600b_basus04.u12 | **required** | no | `sb2m600b_basus04.u12`, 2048, `71f210163e4268cba2dd78a97c4d8f5dcebf980e`, `8ee6030e`, ideal |
| `osi.monde01` | sb2m600b_monde01.u13 | **required** | no | `sb2m600b_monde01.u13`, 2048, `4a0241c4015b94c436d0f0f58b3dd9d5207cd847`, `95a44d2e`, ideal |
| `osi.chgsup2` | sb2m600b_chgsup2.u41 | **required** | no | `sb2m600b_chgsup2.u41`, 2048, `87c6271497c5b00a974d905766e91bb965180594`, `735f5e0a`, ideal |
| `osi.basuk01` | uk101_basuk01.ic9 | **required** | no | `uk101_basuk01.ic9`, 2048, `b2c3d1af0c4f3cead1dbd44aaf5a11680880f772`, `9d3caa92`, ideal |
| `osi.basuk03` | uk101_basuk03.ic11 | **required** | no | `uk101_basuk03.ic11`, 2048, `54bd33522a5d1991086eeeff3a4f73c026be45b6`, `0d011242`, ideal |
| `osi.basuk04` | uk101_basuk04.ic12 | **required** | no | `uk101_basuk04.ic12`, 2048, `dca78be4b98317413376d69119942d692e39575a`, `667223e8`, ideal |
| `osi.monuk02` | uk101_monuk02.ic13 | **required** | no | `uk101_monuk02.ic13`, 2048, `74f0934014fdf83d33c8d3579e562b53c0683270`, `e5b7028d`, ideal |
| `osi.monuk02_alt` | uk101_monuk02_alt.ic13 | optional | no | `uk101_monuk02_alt.ic13`, 2048, `2bbbcd0ca18103fd68afcf64a7483653b925d83e`, `04ac5822`, ideal |
| `osi.chguk101` | uk101_chguk101.ic41 | **required** | no | `uk101_chguk101.ic41`, 2048, `baa66a7a48e4d62282671ef53abfaf450b888b70`, `fce2c84a`, ideal |

## Micronique Hector (`hector`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `hector.interact_interact.rom` | Interact Family Computer ROM | optional | no | `interact_interact.rom`, 2048, `405806c97378abcf7c7b0d549430c78c7fc60ba2`, `1aa50444`, ideal |
| `hector.hector1_hector1.rom` | Hector 1 ROM | optional | no | `hector1_hector1.rom`, 4096, `1c106d6732bed743d8283d39e5b8248271f18c42`, `3be6628b`, ideal |
| `hector.hec2hr_2hr.bin` | Hector 2HR ROM | optional | no | `hec2hr_2hr.bin`, 4096, `8c8b089166122eee565addaed10f84c5ce6d849b`, `84b9e672`, ideal |
| `hector.victor_victor.rom` | Victor ROM | optional | no | `victor_victor.rom`, 4096, `d0f1bdcd39917fafc8859223ab38eee2a7dc85ff`, `d1e9508f`, ideal |
| `hector.hec2hrp_hector2hrp.rom` | Hector 2HR+ ROM | optional | no | `hec2hrp_hector2hrp.rom`, 16384, `71695941d689827356042ee52ffe55ce7e6b8ecd`, `983f52e4`, ideal |
| `hector.hec2hrx_hector2hrx.rom` | Hector HRX ROM | optional | no | `hec2hrx_hector2hrx.rom`, 16384, `744336b2acc76acd7c245b562bdc96dca155b066`, `f047c521`, ideal |
| `hector.hec2hrx_d800k.bin` | Hector Disc II ROM | optional | no | `hec2hrx_d800k.bin`, 4096, `9782ee58f570042608d9d568b2c3fc4c6d87d8b9`, `831bd584`, ideal |
| `hector.hec2mdhrx_mdic1.bin` | Hector HRX mini-disc ROM 1 | optional | no | `hec2mdhrx_mdic1.bin`, 8192, `e7bba14a72605238d2f8299da029b8320a563254`, `ddda1065`, ideal |
| `hector.hec2mdhrx_mdic3.bin` | Hector HRX mini-disc ROM 3 | optional | no | `hec2mdhrx_mdic3.bin`, 8192, `ddf441f40df014b237cdf17430d1989f3a452d04`, `87801816`, ideal |
| `hector.hec2mdhrx_mdicmb.bin` | Hector HRX mini-disc Forth ROM | optional | no | `hec2mdhrx_mdicmb.bin`, 8192, `f2925b68002307562e2ea5e36b740e5458f0f0eb`, `d8090747`, ideal |
| `hector.hec2mx40_mx40c_page0.rom` | Hector MX 40c ROM page 0 | optional | no | `hec2mx40_mx40c_page0.rom`, 16384, `0c8c2e396ec8eb995d2b621abe06b6968ca5d0aa`, `9bb5566d`, ideal |
| `hector.hec2mx40_mx40c_page1.rom` | Hector MX 40c ROM page 1 | optional | no | `hec2mx40_mx40c_page1.rom`, 16384, `062aa6df0b554b85774d4b5edeea8496a4baca35`, `192a76fa`, ideal |
| `hector.hec2mx40_mx40c_page2.rom` | Hector MX 40c ROM page 2 | optional | no | `hec2mx40_mx40c_page2.rom`, 16384, `66624ea040cb7ede4720ad2eca0738d0d3bad89a`, `ef1b2654`, ideal |
| `hector.hec2mx40_d800k.bin` | Hector MX 40c Disc II ROM | optional | no | `hec2mx40_d800k.bin`, 4096, `9782ee58f570042608d9d568b2c3fc4c6d87d8b9`, `831bd584`, ideal |
| `hector.hec2mx80_mx80c_page0.rom` | Hector MX 80c ROM page 0 | optional | no | `hec2mx80_mx80c_page0.rom`, 16384, `542391e482271be0997b069cf13c8b5dae28feec`, `a75945cf`, ideal |
| `hector.hec2mx80_mx80c_page1.rom` | Hector MX 80c ROM page 1 | optional | no | `hec2mx80_mx80c_page1.rom`, 16384, `5de291bf3ae0320915133b99f1a088cb56c41658`, `4615f57c`, ideal |
| `hector.hec2mx80_mx80c_page2.rom` | Hector MX 80c ROM page 2 | optional | no | `hec2mx80_mx80c_page2.rom`, 16384, `48307132e0f3fad0262859bb8142d108f694a436`, `2d5d975e`, ideal |
| `hector.hec2mx80_d800k.bin` | Hector MX 80c Disc II ROM | optional | no | `hec2mx80_d800k.bin`, 4096, `9782ee58f570042608d9d568b2c3fc4c6d87d8b9`, `831bd584`, ideal |

## Acorn Archimedes (`archimedes`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `archimedes.030.0` | aa310_0276,322-01.rom | optional | no | `aa310_0276,322-01.rom`, 131072, `13d8470f1cb2c1d15530bc7fa8a95ecc4a371cf3`, `e6862d4c`, ideal |
| `archimedes.030.1` | aa310_0276,323-01.rom | optional | no | `aa310_0276,323-01.rom`, 131072, `f37e744ba0e48861815683b24612b0dd69d6ea8b`, `a9aeb4cf`, ideal |
| `archimedes.030.2` | aa310_0276,324-01.rom | optional | no | `aa310_0276,324-01.rom`, 131072, `efdee41d9811b05a726af9ba135e0178bb1749e5`, `7a175186`, ideal |
| `archimedes.030.3` | aa310_0276,325-01.rom | optional | no | `aa310_0276,325-01.rom`, 131072, `7a6b5d7bb94ff5e2a31469ab024c8b2d4d295709`, `7a8811b8`, ideal |
| `archimedes.120.0` | aa310_0277,022-02.rom | optional | no | `aa310_0277,022-02.rom`, 131072, `e4f3f1e37b84e716d75a32aa291a9189371daa1c`, `03bfe550`, ideal |
| `archimedes.120.1` | aa310_0277,023-02.rom | optional | no | `aa310_0277,023-02.rom`, 131072, `e1979a8d3586c006e3837ff721cfa5439e6394bc`, `89ece77c`, ideal |
| `archimedes.120.2` | aa310_0277,024-02.rom | optional | no | `aa310_0277,024-02.rom`, 131072, `9fb3761571141bd51936daf03fa4f94fca177356`, `2302db86`, ideal |
| `archimedes.120.3` | aa310_0277,025-02.rom | optional | no | `aa310_0277,025-02.rom`, 131072, `078ef64aa8a7196d0ee4bca9926a74ade0a36173`, `1546a0da`, ideal |
| `archimedes.200.0` | aa310_0283,022-01.rom | optional | no | `aa310_0283,022-01.rom`, 131072, `758adaf6f73b4041a680cdf9a0b2107da12ca5a0`, `24291ebf`, ideal |
| `archimedes.200.1` | aa310_0283,023-01.rom | optional | no | `aa310_0283,023-01.rom`, 131072, `2db7f06e692c3191b2e131d55a1cf997e226c7c6`, `44a134f1`, ideal |
| `archimedes.200.2` | aa310_0283,024-01.rom | optional | no | `aa310_0283,024-01.rom`, 131072, `779fcb13ce4107c27a003cdc848e8a5b7e039268`, `997f42b6`, ideal |
| `archimedes.200.3` | aa310_0283,025-01.rom | optional | no | `aa310_0283,025-01.rom`, 131072, `0e0631ee43acf3d005f24a4d5c11c5c60e6f29a2`, `6335dba2`, ideal |
| `archimedes.201.0` | aa310_0270,601-01.rom | optional | no | `aa310_0270,601-01.rom`, 131072, `2ccdbda7494824180426d66cd38659f6ee55a045`, `29e2890b`, ideal |
| `archimedes.201.1` | aa310_0270,602-01.rom | optional | no | `aa310_0270,602-01.rom`, 131072, `2d39a5027fd164fd9409e38074c68731622406bb`, `dd1e4893`, ideal |
| `archimedes.201.2` | aa310_0270,603-01.rom | optional | no | `aa310_0270,603-01.rom`, 131072, `87376fba36757b311f6c4178c2ac04d8a4ad063a`, `985a8703`, ideal |
| `archimedes.201.3` | aa310_0270,604-01.rom | optional | no | `aa310_0270,604-01.rom`, 131072, `27595da90d76d3b25b55e176e0688740c5ce39de`, `f23e4c8d`, ideal |
| `archimedes.300.0` | aa310_0270,251-01.rom | optional | no | `aa310_0270,251-01.rom`, 524288, `d3233f76d5750e04ef2bc39d5b2dfd96e6a03c45`, `023115a9`, ideal<br>`aa5000_0270,251-01.rom`, 524288, `d3233f76d5750e04ef2bc39d5b2dfd96e6a03c45`, `023115a9`, ideal |
| `archimedes.300.1` | aa310_0270,252-01.rom | optional | no | `aa310_0270,252-01.rom`, 524288, `4b801dcce4d268d5e4c2680efa23acb29e4f907f`, `6db01129`, ideal<br>`aa5000_0270,252-01.rom`, 524288, `4b801dcce4d268d5e4c2680efa23acb29e4f907f`, `6db01129`, ideal |
| `archimedes.300.2` | aa310_0270,253-01.rom | optional | no | `aa310_0270,253-01.rom`, 524288, `c53c35b847d300989163f9e779590d1853e8adaf`, `d749a9f2`, ideal<br>`aa5000_0270,253-01.rom`, 524288, `c53c35b847d300989163f9e779590d1853e8adaf`, `d749a9f2`, ideal |
| `archimedes.300.3` | aa310_0270,254-01.rom | optional | no | `aa310_0270,254-01.rom`, 524288, `b815bdf31dd99e5b4f2d99790cc28ee8cd907b43`, `5b13c523`, ideal<br>`aa5000_0270,254-01.rom`, 524288, `b815bdf31dd99e5b4f2d99790cc28ee8cd907b43`, `5b13c523`, ideal |
| `archimedes.310.0` | aa310_0296,041-01.rom | optional | no | `aa310_0296,041-01.rom`, 524288, `4ab53a53c531bfbecdd441c82d9f4c0517682dde`, `b7499ef8`, ideal<br>`aa5000_0296,041-01.rom`, 524288, `4ab53a53c531bfbecdd441c82d9f4c0517682dde`, `b7499ef8`, ideal |
| `archimedes.310.1` | aa310_0296,042-01.rom | optional | no | `aa310_0296,042-01.rom`, 524288, `c9308cee92cca2a626d8577ec99485ad58b8da2a`, `d55a854c`, ideal<br>`aa5000_0296,042-01.rom`, 524288, `c9308cee92cca2a626d8577ec99485ad58b8da2a`, `d55a854c`, ideal |
| `archimedes.310.2` | aa310_0296,043-01.rom | optional | no | `aa310_0296,043-01.rom`, 524288, `88b02bd3df94b56284ffad1c24fa140249b7cb63`, `19bc549a`, ideal<br>`aa5000_0296,043-01.rom`, 524288, `88b02bd3df94b56284ffad1c24fa140249b7cb63`, `19bc549a`, ideal |
| `archimedes.310.3` | aa310_0296,044-01.rom | optional | no | `aa310_0296,044-01.rom`, 524288, `a200dca6dbee7c0be25a7e5363a6a3e6455a3bf3`, `bf86f497`, ideal<br>`aa5000_0296,044-01.rom`, 524288, `a200dca6dbee7c0be25a7e5363a6a3e6455a3bf3`, `bf86f497`, ideal |
| `archimedes.311.0` | aa310_0296,041-02.rom | **required** | no | `aa310_0296,041-02.rom`, 524288, `2740312b32e9cb8ca6cba9f7b33b68dc0dfab810`, `84185879`, ideal<br>`aa5000_0296,041-02.rom`, 524288, `2740312b32e9cb8ca6cba9f7b33b68dc0dfab810`, `84185879`, ideal |
| `archimedes.311.1` | aa310_0296,042-02.rom | **required** | no | `aa310_0296,042-02.rom`, 524288, `144f8f55f06d6d0752f2f989f4f5c7cec38a43ea`, `c7584553`, ideal<br>`aa5000_0296,042-02.rom`, 524288, `144f8f55f06d6d0752f2f989f4f5c7cec38a43ea`, `c7584553`, ideal |
| `archimedes.311.2` | aa310_0296,043-02.rom | **required** | no | `aa310_0296,043-02.rom`, 524288, `f9c9d4eb2f465b44353257594e631d0e3706f651`, `ff5acf17`, ideal<br>`aa5000_0296,043-02.rom`, 524288, `f9c9d4eb2f465b44353257594e631d0e3706f651`, `ff5acf17`, ideal |
| `archimedes.311.3` | aa310_0296,044-02.rom | **required** | no | `aa310_0296,044-02.rom`, 524288, `5b48e8b66ba86568e2225d60f34e201dd5f5d52a`, `e2a3480e`, ideal<br>`aa5000_0296,044-02.rom`, 524288, `5b48e8b66ba86568e2225d60f34e201dd5f5d52a`, `e2a3480e`, ideal |
| `archimedes.arthur.0` | aa310_cmos_arthur.bin | optional | no | `aa310_cmos_arthur.bin`, 256, `f0eae9a535505d82ba3488ddb7895434df940d73`, `4fc66ddc`, ideal |
| `archimedes.riscos2.0` | aa310_cmos_riscos2.bin | optional | no | `aa310_cmos_riscos2.bin`, 256, `96163285797e0d54017d8d4ae87835328a4658bd`, `1ecf3369`, ideal |
| `archimedes.riscos3.0` | aa310_cmos_riscos3.bin | **required** | no | `aa310_cmos_riscos3.bin`, 256, `9dab30b4c3305e1142819687889fca334b532679`, `96ed59b2`, ideal<br>`aa5000_cmos_riscos3.bin`, 256, `9dab30b4c3305e1142819687889fca334b532679`, `96ed59b2`, ideal<br>`aa3010_cmos_riscos3.bin`, 256, `9dab30b4c3305e1142819687889fca334b532679`, `96ed59b2`, ideal |
| `archimedes.test.0` | aa310_0276,146-01.rom | optional | no | `aa310_0276,146-01.rom`, 65536, `9eb5bd7ad0958f194a3416d79d7e01e4c45741e1`, `9c45283c`, ideal |
| `archimedes.test.1` | aa310_0276,147-01.rom | optional | no | `aa310_0276,147-01.rom`, 65536, `1c8e39c69d4ae1b674e0f732aaa62a4403998f41`, `ad94e17f`, ideal |
| `archimedes.test.2` | aa310_0276,148-01.rom | optional | no | `aa310_0276,148-01.rom`, 65536, `dd7d216967524e64d1a03076a6081461ec8528c3`, `1ab02f2d`, ideal |
| `archimedes.test.3` | aa310_0276,149-01.rom | optional | no | `aa310_0276,149-01.rom`, 65536, `790af8a4c74d0f6714d528f7502443ce5898a618`, `5fd6a406`, ideal |
| `archimedes.a3010.4` | aa3010_0296,061-02.ic17 | optional | no | `aa3010_0296,061-02.ic17`, 1048576, `b2f1911e53d7377f2e69e1a870139745d3df494b`, `552fc3aa`, ideal |
| `archimedes.a3010.5` | aa3010_0296,062-02.ic18 | optional | no | `aa3010_0296,062-02.ic18`, 1048576, `b309e1dd85670a06d77ec504dbbec6c42336329f`, `308d5a4a`, ideal |

## Atari ST (`atarist`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atarist.keyboard` | Atari ST keyboard | optional | no | `keyboard.u1`, 4096, `1102f20d38f333234041c13687d82528b7cde2e1`, `0296915d`, ideal |
| `atarist.tos106.bin` | Atari TOS 1.06, English (US) | optional | no | `tos106.bin`, 262144, `6a850810a92fdb1e64d005a06ea4079f51c97145`, `a2e25337`, ideal |
| `atarist.tos162.bin` | Atari TOS 1.62, English (US) | optional | no | `tos162.bin`, 262144, `42b875f542e5b728905d819c83c31a095a6a1904`, `1c1a4eba`, ideal |
| `atarist.tos106de.bin` | Atari TOS 1.06, German | optional | no | `tos106de.bin`, 262144, `3b8cf5ffa41b252eb67f8824f94608fa4005d6dd`, `7c67c5c9`, ideal |
| `atarist.tos162de.bin` | Atari TOS 1.62, German | optional | no | `tos162de.bin`, 262144, `10d9f61705048ee3dcbec67df741bed49b922149`, `2cdeb5e5`, ideal |
| `atarist.tos106es.bin` | Atari TOS 1.06, Spanish | optional | no | `tos106es.bin`, 262144, `3a18f342c8288c0bc1879b7a209c73d5d57f7e81`, `5cd2a540`, ideal |
| `atarist.tos106fr.bin` | Atari TOS 1.06, French | optional | no | `tos106fr.bin`, 262144, `7d7e3cef435caa2fd7733a3fbc6930cb9ea7bcbc`, `b6e58a46`, ideal |
| `atarist.tos162fr.bin` | Atari TOS 1.62, French | optional | no | `tos162fr.bin`, 262144, `041e134da613f718fca8bd47cd7733076e8d7588`, `0ab003be`, ideal |
| `atarist.tos106it.bin` | Atari TOS 1.06, Italian | optional | no | `tos106it.bin`, 262144, `28dc74e5e0fa56b685bbe15f9837f52684fee9fd`, `d3a55216`, ideal |
| `atarist.tos162se.bin` | Atari TOS 1.62, Swedish | optional | no | `tos162se.bin`, 262144, `6e5454e861dbf4c46ce5020fc566c31202087b88`, `90f124b1`, ideal |
| `atarist.tos106uk.bin` | Atari TOS 1.06, English (UK) | optional | no | `tos106uk.bin`, 262144, `06f9ea322e74b682df0396acfaee8cb4d9c90cad`, `d72fea29`, ideal |
| `atarist.tos162uk.bin` | Atari TOS 1.62, English (UK) | optional | no | `tos162uk.bin`, 262144, `70db24a7c252392755849f78940a41bfaebace71`, `d1c6f2fa`, ideal |
| `atarist.tos100.bin` | Atari TOS 1.00, English (US) | optional | no | `tos100.bin`, 196608, `7bcc2311d122f451bd03c9763ade5a119b2f90da`, `d331af30`, ideal |
| `atarist.tos102.bin` | Atari TOS 1.02, English (US) | optional | no | `tos102.bin`, 196608, `735793fdba07fe8d5295caa03484f6ef3de931f5`, `d3c32283`, ideal |
| `atarist.tos104.bin` | Atari TOS 1.04, English (US) | optional | no | `tos104.bin`, 196608, `2487f330b0895e5d88d580d4ecb24061125e88ad`, `90f4fbff`, ideal |
| `atarist.tos102de.bin` | Atari TOS 1.02, German | optional | no | `tos102de.bin`, 196608, `cad5d2902e875d8bf0a14dc5b5b8080b30254148`, `36a0058e`, ideal |
| `atarist.tos104de.bin` | Atari TOS 1.04, German | optional | no | `tos104de.bin`, 196608, `5313733f91b083c6265d93674cb9d0b7efd02da8`, `62b82b42`, ideal |
| `atarist.tos102fr.bin` | Atari TOS 1.02, French | optional | no | `tos102fr.bin`, 196608, `f5a79aac0a4e812ca77b6ac51d58d98726f331fe`, `8688fce6`, ideal |
| `atarist.tos104fr.bin` | Atari TOS 1.04, French | optional | no | `tos104fr.bin`, 196608, `20dba880344b810cf63cec5066797c5a971db870`, `a305a404`, ideal |
| `atarist.tos102se.bin` | Atari TOS 1.02, Swedish | optional | no | `tos102se.bin`, 196608, `433de547e09576743ae9ffc43d43f2279782e127`, `673fd0c2`, ideal |
| `atarist.tos104se.bin` | Atari TOS 1.04, Swedish | optional | no | `tos104se.bin`, 196608, `b7ad34d5cdfbe86ea74ae79eca11dce421a7bbfd`, `80ecfdce`, ideal |
| `atarist.tos102sg.bin` | Atari TOS 1.02, Swiss German | optional | no | `tos102sg.bin`, 196608, `45acb2fc4b1b13bd806c751aebd66c8304fc79bc`, `5fe16c66`, ideal |
| `atarist.tos104sg.bin` | Atari TOS 1.04, Swiss German | optional | no | `tos104sg.bin`, 196608, `aa40bf7203f02b2251b9e4850a1a73ff1c7da106`, `e58f0bdf`, ideal |
| `atarist.tos102uk.bin` | Atari TOS 1.02, English (UK) | optional | no | `tos102uk.bin`, 196608, `87900a40a890fdf03bd08be6c60cc645855cbce5`, `3b5cd0c5`, ideal |
| `atarist.tos104uk.bin` | Atari TOS 1.04, English (UK) | optional | no | `tos104uk.bin`, 196608, `9526ef63b9cb1d2a7109e278547ae78a5c1db6c6`, `a50d1d43`, ideal |
| `atarist.tos100de.bin` | Atari TOS 1.00, German | optional | no | `tos100de.bin`, 196608, `663d9c87cfb44ae8ada855fe9ed3cccafaa7a4ce`, `16e3e979`, ideal |
| `atarist.tos104es.bin` | Atari TOS 1.04, Spanish | optional | no | `tos104es.bin`, 196608, `df63f8ac09125d0877b55d5ba1282779b7f99c16`, `f4e8ecd2`, ideal |
| `atarist.tos100fr.bin` | Atari TOS 1.00, French | optional | no | `tos100fr.bin`, 196608, `ecb00a2e351a6205089a281b4ce6e08959953704`, `2b7f2117`, ideal |
| `atarist.tos104nl.bin` | Atari TOS 1.04, Dutch | optional | no | `tos104nl.bin`, 196608, `6de7c96b2d2e5c68778f4bce3eaf85a4e121f166`, `bb4370d4`, ideal |
| `atarist.tos100uk.bin` | Atari TOS 1.00, English (UK) | optional | no | `tos100uk.bin`, 196608, `9a6e4c88533a9eaa4d55cdc040e47443e0226eb2`, `1a586c64`, ideal |
| `atarist.tos206.bin` | Atari TOS 2.06, English (US) | optional | no | `tos206.bin`, 262144, `ee58768bdfc602c9b14942ce5481e97dd24e7c83`, `3f2f840f`, ideal |
| `atarist.tos206de.bin` | Atari TOS 2.06, German | optional | no | `tos206de.bin`, 262144, `d1da866560734289c4305f1028c36291d331d417`, `143cd2ab`, ideal |
| `atarist.tos206fr.bin` | Atari TOS 2.06, French | optional | no | `tos206fr.bin`, 262144, `387da431e6e3dd2e0c4643207e67d06cf33618c3`, `e3a99ca7`, ideal |
| `atarist.tos206se.bin` | Atari TOS 2.06, Swedish | optional | no | `tos206se.bin`, 262144, `ebdf5a4cf08471cd315a91683fcb24e0f029d451`, `be61906d`, ideal |
| `atarist.tos206uk.bin` | Atari TOS 2.06, English (UK) | optional | no | `tos206uk.bin`, 262144, `2400ea95f547d6ea754a99d05d8530c03f8b28e3`, `08538e39`, ideal |
| `atarist.tos205de.bin` | Atari TOS 2.05, German | optional | no | `tos205de.bin`, 262144, `084e083422f8fd9ac7a2490f19b81809c52b91b4`, `518b24e6`, ideal |
| `atarist.tos205es.bin` | Atari TOS 2.05, Spanish | optional | no | `tos205es.bin`, 262144, `317715ad8de718b5acc7e27ecf1eb833c2017c91`, `2a426206`, ideal |
| `atarist.tos205fr.bin` | Atari TOS 2.05, French | optional | no | `tos205fr.bin`, 262144, `83963b0feb0d119b2ca6f51e483e8c20e6ab79e1`, `27b83d2f`, ideal |
| `atarist.tos205it.bin` | Atari TOS 2.05, Italian | optional | no | `tos205it.bin`, 262144, `8e0581b442384af69345738849cf440d72f6e6ab`, `b28bf5a1`, ideal |
| `atarist.tos205se.bin` | Atari TOS 2.05, Swedish | optional | no | `tos205se.bin`, 262144, `c065b1a9a2e42e5e373333e99be829028902acaa`, `6d49ccbe`, ideal |
| `atarist.etos192us.img` | EmuTOS 1.4 (free), 192K, English (US) | optional | yes | `etos192us.img`, 196608, `c03ae6379c88b31303dd6ebe63087054f716cba0`, `198c29f9`, ideal |
| `atarist.etos256us.img` | EmuTOS 1.4 (free), 256K, English (US) | optional | yes | `etos256us.img`, 262144, `2e0a0160d14e5340913b330aa7fe817adcf62365`, `4a05c52f`, ideal |
| `atarist.etos192uk.img` | EmuTOS 1.4 (free), 192K, English (UK) | optional | yes | `etos192uk.img`, 196608, `904ea9dc09ff8286f6e0272c12255dfe85beb17a`, `ffc31992`, ideal |
| `atarist.etos256uk.img` | EmuTOS 1.4 (free), 256K, English (UK) | optional | yes | `etos256uk.img`, 262144, `b9dba5346cdd237fe4ba8d89d04bc4d82e4eec72`, `10ffd4bd`, ideal |
| `atarist.etos192de.img` | EmuTOS 1.4 (free), 192K, German | optional | yes | `etos192de.img`, 196608, `8bd958c6e90b6735694491eba402d15110e5273e`, `221accdb`, ideal |
| `atarist.etos256de.img` | EmuTOS 1.4 (free), 256K, German | optional | yes | `etos256de.img`, 262144, `d513f9fe9e0012023f6721cf41218b092d8fa67d`, `69cbdb42`, ideal |
| `atarist.etos192fr.img` | EmuTOS 1.4 (free), 192K, French | optional | yes | `etos192fr.img`, 196608, `c4241b0e55c02e9171d407615b6e1d5bd76cdcb4`, `42cf26d0`, ideal |
| `atarist.etos256fr.img` | EmuTOS 1.4 (free), 256K, French | optional | yes | `etos256fr.img`, 262144, `cb1d3b98074c7edbf0fb0c86be9813ff3caa5ab6`, `51ea0756`, ideal |
| `atarist.etos192se.img` | EmuTOS 1.4 (free), 192K, Swedish | optional | yes | `etos192se.img`, 196608, `13f32055ff5afaa73b8cec1add8a2b010733ac6c`, `b6531114`, ideal |
| `atarist.etos256se.img` | EmuTOS 1.4 (free), 256K, Swedish | optional | yes | `etos256se.img`, 262144, `2564c15eda04d022df46117031c511b5f95aad26`, `abb9b73c`, ideal |
| `atarist.etos192sg.img` | EmuTOS 1.4 (free), 192K, Swiss German | optional | yes | `etos192sg.img`, 196608, `bb9d0bf384cc8688534d05e17172da42a0eec9ab`, `7762a207`, ideal |
| `atarist.etos256sg.img` | EmuTOS 1.4 (free), 256K, Swiss German | optional | yes | `etos256sg.img`, 262144, `582e68bf488a13085bbdea486b105a46689f447e`, `e6ae58c4`, ideal |
| `atarist.etos192es.img` | EmuTOS 1.4 (free), 192K, Spanish | optional | yes | `etos192es.img`, 196608, `7baea8bec86732a273f52e5a12608fb968df97db`, `46f3ae26`, ideal |
| `atarist.etos256es.img` | EmuTOS 1.4 (free), 256K, Spanish | optional | yes | `etos256es.img`, 262144, `d6598355a67c53151835c754f3535a855e2f3248`, `9909b581`, ideal |
| `atarist.etos192nl.img` | EmuTOS 1.4 (free), 192K, Dutch | optional | yes | `etos192nl.img`, 196608, `4a6e7a317af741a0d660faeccbd07b86d42c6f66`, `6a7ebcc5`, ideal |
| `atarist.etos256nl.img` | EmuTOS 1.4 (free), 256K, Dutch | optional | yes | `etos256nl.img`, 262144, `404fb67e66b74028e13891b58d1bfe287e500b41`, `8bad7f2e`, ideal |
| `atarist.etos192it.img` | EmuTOS 1.4 (free), 192K, Italian | optional | yes | `etos192it.img`, 196608, `12baec95912dc949d8d5f2093c69d8592f40f008`, `6d4c602e`, ideal |
| `atarist.etos256it.img` | EmuTOS 1.4 (free), 256K, Italian | optional | yes | `etos256it.img`, 262144, `7f73d4f984735175ecdbe0c67cb20c3c88bb615c`, `7344b938`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## Sharp X68000 (`x68000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `x68000.characters` | character generator ROM (cgrom.dat) | **required** | no | `cgrom.dat`, 786432, `8d72c5b4d63bb14c5dbdac495244d659aa1498b6`, `9f3195f1`, ideal |
| `x68000.ipl` | IPL ROM 1.0 (iplrom.dat) | **required** | no | `iplrom.dat`, 131072, `0ed038ed2133b9f78c6e37256807424e0d927560`, `72bdf532`, ideal |
| `x68000.ipl-scsi` | SUPER's and XVI's IPL ROM 1.1 (iplromxv.dat) | optional | no | `iplromxv.dat`, 131072, `e33cdcdb69cd257b0b211ef46e7a8b144637db57`, `00eeb408`, ideal |
| `x68000.scsi-super` | SUPER's SCSI ROM (scsiinsu.bin) | optional | no | `scsiinsu.bin`, 8192, `15a17798839a3f7f361119205aebc301c2df5967`, `f65a3e24`, ideal |
| `x68000.scsi-xvi` | XVI's SCSI ROM (scsiinco.bin) | optional | no | `scsiinco.bin`, 8192, `101a9bba8ea4bb90965c144bcfd7182f889ab958`, `2485e14d`, ideal |
| `x68000.ipl-x68030` | X68030's IPL ROM 1.3 (iplrom30.dat) | optional | no | `iplrom30.dat`, 131072, `239e9124568c862c31d9ec0605e32373ea74b86a`, `e8f8fdad`, ideal |
| `x68000.rom-x68030` | X68030's SCSI and Human68k ROM (rom30.dat) | optional | no | `rom30.dat`, 131072, `80419ca72ff027fab29f0760f38b05905dd2fcae`, `5d33b5da`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## Sinclair QL (`ql`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ql.ipc8049.ic24` | Sinclair QL 8049 ROM | **required** | no | `ipc8049.ic24`, 2048, `fcb1c97ee7c66e5b6d8fbb57c06fd2f6509f2e1b`, `6a0d1f20`, ideal |
| `ql.ql.js-0000.ic33` | Sinclair QL JS ROM, ql.js 0000.ic33 | **required** | no | `ql.js 0000.ic33`, 32768, `59fd4372771a630967ee102760f4652904d7d5fa`, `1bbad3b8`, ideal |
| `ql.ql.js-8000.ic34` | Sinclair QL JS ROM, ql.js 8000.ic34 | **required** | no | `ql.js 8000.ic34`, 16384, `b8c9203026a7de6a44bd0942ec9343e8b222cb41`, `c970800e`, ideal |
| `ql.ql.jm-0000.ic33` | Sinclair QL JM ROM, ql.jm 0000.ic33 | optional | no | `ql.jm 0000.ic33`, 32768, `7929e716dfe88318bbe99e34f47d039957fe3cc0`, `1f8e840a`, ideal |
| `ql.ql.jm-8000.ic34` | Sinclair QL JM ROM, ql.jm 8000.ic34 | optional | no | `ql.jm 8000.ic34`, 16384, `1e7c47a59fc40bd96dfefc2f4d86827c15f0199e`, `9168a2e9`, ideal |
| `ql.ah.ic33.1` | Sinclair QL AH ROM, ah.ic33.1 | optional | no | `ah.ic33.1`, 16384, `142d6f01a9621aff5e0ad678bd3cbf5cde0db801`, `a9b4d2df`, ideal |
| `ql.ah.ic33.2` | Sinclair QL AH ROM, ah.ic33.2 | optional | no | `ah.ic33.2`, 16384, `ff6f597b30ea03ce480a3d6728fd1d858da34d6a`, `36488e4e`, ideal |
| `ql.ah.ic34` | Sinclair QL AH ROM, ah.ic34 | optional | no | `ah.ic34`, 16384, `bdd10d111e7ba488551a27c8d3b2743917ff1307`, `61259d4c`, ideal |
| `ql.tb.ic33` | Sinclair QL TB ROM, tb.ic33 | optional | no | `tb.ic33`, 32768, `7df8028e6671afc4ebd5f65bf6c2d6019181f239`, `1c86d688`, ideal |
| `ql.tb.ic34` | Sinclair QL TB ROM, tb.ic34 | optional | no | `tb.ic34`, 16384, `9d6bc0b794541a4cec2203256ae92c7e68d1011d`, `de7f9669`, ideal |
| `ql.minerva.rom` | Sinclair QL Minerva 1.89 ROM, minerva.rom | optional | no | `minerva.rom`, 49152, `84a99c4df13b97f90baf1ec8cb6c2e52e3e1bb4d`, `930befe3`, ideal |
| `ql.jsu.ic33` | Sinclair QL US (JSU) ROM, jsu.ic33 | optional | no | `jsu.ic33`, 32768, `c06f92eabaf3e6dd298c51cb7f7535d8ef0ef9c5`, `e397f49f`, ideal |
| `ql.jsu.ic34` | Sinclair QL US (JSU) ROM, jsu.ic34 | optional | no | `jsu.ic34`, 16384, `9fbc3e42ec463fa42f9c535d63780ff53a9313ec`, `3debbacc`, ideal |
| `ql.mf.ic33` | Sinclair QL German (MF) ROM, mf.ic33 | optional | no | `mf.ic33`, 32768, `d3bcd0614cf9b52e9d7fc2832e11463e5030476b`, `49c40563`, ideal |
| `ql.mf.ic34` | Sinclair QL German (MF) ROM, mf.ic34 | optional | no | `mf.ic34`, 16384, `c3603768c08535c25f077eed02fb80128aff13d9`, `5974616b`, ideal |
| `ql.mgg.ic33` | Sinclair QL German (MGG) ROM, mgg.ic33 | optional | no | `mgg.ic33`, 32768, `cd02a3cd79af90d48b65077d0571efc2f12f146e`, `b4e468fd`, ideal |
| `ql.mgg.ic34` | Sinclair QL German (MGG) ROM, mgg.ic34 | optional | no | `mgg.ic34`, 16384, `ffc0be9649f26019d7be82925c18dc699259877f`, `54959d40`, ideal |
| `ql.mge.ic33` | Sinclair QL Spanish (MGE) ROM, mge.ic33 | optional | no | `mge.ic33`, 32768, `bf5af7e53a472d4e9871f182210787d601db0634`, `d5293bde`, ideal |
| `ql.mge.ic34` | Sinclair QL Spanish (MGE) ROM, mge.ic34 | optional | no | `mge.ic34`, 16384, `bd2868656008de85d7c191598588017ae8aa3339`, `a694f8d7`, ideal |
| `ql.mgi.ic34` | Sinclair QL Italian (MGI) ROM, mgi.ic34 | optional | no | `mgi.ic34`, 16384, `162b1052737500f3c13497cdf0f813ba006bdae9`, `a2fdfb83`, ideal |
| `ql.efp.ic33` | Sinclair QL Greek (EFP) ROM, efp.ic33 | optional | no | `efp.ic33`, 32768, `43c1e0215cf540cbbda240b1048910ff55681059`, `eb181641`, ideal |
| `ql.efp.ic34` | Sinclair QL Greek (EFP) ROM, efp.ic34 | optional | no | `efp.ic34`, 16384, `f9dc571d2d4f68520b306ecc7516acaeea69ec0d`, `4c3b34b7`, ideal |
| `ql.MGF_rom` | Sinclair QL French (MGF) ROM, MGF_rom | optional | no | `MGF_rom`, 49152, `a87123c84377af1dd7361ad97dd4fba127892e98`, `30480c1e`, ideal |
| `ql.MGS200_ROM` | Sinclair QL Swedish (MGS 2.00) ROM, MGS200_ROM | optional | no | `MGS200_ROM`, 49152, `4c3dba54b85e86ee2da1666c92d2e8d34ddadfdc`, `4786dcbc`, ideal |
| `ql.MGS115_ROM` | Sinclair QL Swedish (MGS 1.15) ROM, MGS115_ROM | optional | no | `MGS115_ROM`, 49152, `3e32a6b53c4b5459914749658cd9e10fb717ccfa`, `deda045d`, ideal |
| `ql.MGS113_ROM` | Sinclair QL Swedish (MGS 1.13) ROM, MGS113_ROM | optional | no | `MGS113_ROM`, 49152, `633feb30c81c1ee9446c0bf8a3c7b1c6ed8129d4`, `8eec7c6b`, ideal |
| `ql.MGY.ROM` | Sinclair QL Finnish (MGY) ROM, MGY.ROM | optional | no | `MGY.ROM`, 49152, `78720ccd365a258698f287075d7038e66c1f6c53`, `925e7bf9`, ideal |
| `ql.trumpcard131.rom` | Trump Card ROM, trumpcard131.rom | optional | no | `trumpcard131.rom`, 32768, `de0f67408021a3b33b3916514a5f81d9c8edad93`, `584c7835`, ideal |
| `ql.trumpcard128.rom` | Trump Card ROM, trumpcard128.rom | optional | no | `trumpcard128.rom`, 32768, `3ad584ee74b6a7e46685e6b7bece1abe4d6f6937`, `4591a924`, ideal |
| `ql.trumpcard127.rom` | Trump Card ROM, trumpcard127.rom | optional | no | `trumpcard127.rom`, 32768, `69fa132cb73b9391a70e8fd3e5656890dbc0203f`, `3e053381`, ideal |
| `ql.trumpcard125.rom` | Trump Card ROM, trumpcard125.rom | optional | no | `trumpcard125.rom`, 32768, `9b3458cf3a279ed86ba395dc45c8f26939d6c44d`, `938eaa46`, ideal |
| `ql.thor_4_22.bin` | CST Thor 8 ROM, thor_4_22.bin | optional | no | `thor_4_22.bin`, 32768, `3d7b047d45b572cf9784546d2e763919607a4a2d`, `b50cf6ea`, ideal |
| `ql.SYS_ARGOS4ROMS_ROM_421` | CST Thor 8 ROM, SYS_ARGOS4ROMS_ROM_421 | optional | no | `SYS_ARGOS4ROMS_ROM_421`, 32768, `c486dc980c9f95d834b765afb11363cd42833d0e`, `df645997`, ideal |
| `ql.SYS_ARGOS4ROMS_ROM_410` | CST Thor 8 ROM, SYS_ARGOS4ROMS_ROM_410 | optional | no | `SYS_ARGOS4ROMS_ROM_410`, 32768, `ceac6e3de5e83236b7f218ffabbb8ca1cdebc87a`, `ab6477bf`, ideal |

## Macintosh (`mac`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mac.342-0341-c.u6d` | Macintosh Plus and 512Ke (third) ROM, high byte | **required** | no | `342-0341-c.u6d`, 65536, `41317614ac71eb94941e9952f6ea37407e21ffff`, `f69697e6`, ideal |
| `mac.342-0342-b.u8d` | Macintosh Plus and 512Ke (third) ROM, low byte | **required** | no | `342-0342-b.u8d`, 65536, `72f658c02bae265e8845899582575fb7c784ee87`, `49f25913`, ideal |
| `mac.m0110a` | Macintosh Plus keyboard (M0110A) | **required** | no | `341-0332-a.bin`, 1024, `a80404a122d74721cda13b285c412057c2c78bd7`, `6554f5b6`, ideal |
| `mac.342-0220-a.u6d` | Macintosh 128K ROM, high byte | optional | no | `342-0220-a.u6d`, 32768, `2590ff4af5ac0361babdf0dc5da18e2eecad454a`, `198210ad`, ideal |
| `mac.342-0221-a.u8d` | Macintosh 128K ROM, low byte | optional | no | `342-0221-a.u8d`, 32768, `8507932a854bd28196a17785c8b1851cb53eaf64`, `fd2665c2`, ideal |
| `mac.342-0220-b.u6d` | Macintosh 512K ROM, high byte | optional | no | `342-0220-b.u6d`, 32768, `101ca6570f5a273e400d1a8bc63e15ee0e94153e`, `0dce9a3f`, ideal |
| `mac.342-0221-b.u8d` | Macintosh 512K ROM, low byte | optional | no | `342-0221-b.u8d`, 32768, `575586109e876cffa4a4d472cb38771aa21b70cb`, `d51f376e`, ideal |
| `mac.m0110` | Macintosh keyboard (M0110) | optional | no | `ip8021h_2173.bin`, 1024, `32a3b58afb445a8675b12a4de3aec2fa00c99222`, `5fbd9a94`, ideal |
| `mac.macse.rom` | Macintosh SE ROM | optional | no | `macse.rom`, 262144, `58532b7d0d49659fd5228ac334a1b094f0241968`, `0f7ff80c`, ideal |
| `mac.be06e171.rom` | Macintosh SE FDHD ROM | optional | no | `be06e171.rom`, 262144, `d3670a90273d12e53d86d1228c068cb660b8c9d1`, `f530cb10`, ideal |
| `mac.341-0813__=c=1983-90_apple__japan__910d_d.27c4096_be.ue1` | Macintosh Classic ROM | optional | no | `341-0813__=c=1983-90_apple__japan__910d_d.27c4096_be.ue1`, 524288, `ccd10904ddc0fb6a1d216b2e9effd5ec6cf5a83d`, `510d7d38`, ideal |
| `mac.342-0341-b.u6d` | Macintosh Plus and 512Ke (second) ROM, high byte | optional | no | `342-0341-b.u6d`, 65536, `bf43fa4f5a3dcbbac20f1fe1deedee0895454379`, `65341487`, ideal |
| `mac.342-0342-a.u8d` | Macintosh Plus and 512Ke (second) ROM, low byte | optional | no | `342-0342-a.u8d`, 65536, `679f529fbfc05f9cc98924c53457d2996dfcb1a7`, `fb766270`, ideal |
| `mac.342-0341-a.u6d` | Macintosh Plus and 512Ke (first) ROM, high byte | optional | no | `342-0341-a.u6d`, 65536, `be780580033d914b5035d60b5ebbd66bd1d28a9b`, `5095fe39`, ideal |
| `mac.9779d2c4.rom` | Macintosh II ROM (second) | optional | no | `9779d2c4.rom`, 262144, `db6b504744281369794e26ba71a6e385cf6227fa`, `4df6d054`, ideal |
| `mac.97851db6.rom` | Macintosh II ROM (first) | optional | no | `97851db6.rom`, 262144, `5c264fe976f1e8495d364947c932a5e8309b4300`, `8c8b9d03`, ideal |
| `mac.97221136.rom` | Macintosh IIx, IIcx and SE/30 ROM | optional | no | `97221136.rom`, 262144, `753b94351d94c369616c2c87b19d568dc5e2764e`, `ce3b966f`, ideal |
| `mac.se30vrom.uk6` | Macintosh SE/30 video ROM | optional | no | `se30vrom.uk6`, 8192, `584201cc67d9452b2488f7aaaf91619ed8ce8f03`, `b74c3463`, ideal |
| `mac.342-0008-a.bin` | Macintosh II Video Card ROM | optional | no | `342-0008-a.bin`, 4096, `abe85d8a882bb2b8187a28bd6707fc2f5d77eedd`, `bf50850d`, ideal |
| `mac.3410868.bin` | Macintosh Display Card 8*24 ROM | optional | no | `3410868.bin`, 32768, `4d3c0632711b7b31c8e0c5cfdd7ec1904f178336`, `57f925fa`, ideal |
| `mac.341-0736.um12` | Macintosh IIci ROM, first byte | optional | no | `341-0736.um12`, 131072, `3e39c80b52f40798502fcbdfc97b315545c4c4d3`, `7a1906e6`, ideal |
| `mac.341-0735.um11` | Macintosh IIci ROM, second byte | optional | no | `341-0735.um11`, 131072, `be9f653cab04c304d7ee8d4ec312c23ff5d47efc`, `a8942189`, ideal |
| `mac.342-0734.um10` | Macintosh IIci ROM, third byte | optional | no | `342-0734.um10`, 131072, `e11ca97181faf26cd0d05bd639d65998805c7822`, `07f56402`, ideal |
| `mac.342-0733.um9` | Macintosh IIci ROM, fourth byte | optional | no | `342-0733.um9`, 131072, `fecf849c9ac9717c18c13184e24a471888028e46`, `20c28451`, ideal |
| `mac.350eacf0.rom` | Macintosh LC ROM | optional | no | `350eacf0.rom`, 524288, `6bef5853ae736f3f06c2b4e79772f65910c3b7d4`, `71681726`, ideal |
| `mac.341s0850.bin` | Macintosh LC and LC II Egret ROM | optional | no | `341s0850.bin`, 4352, `95e08ba0c5d4b242f115f104aba9905dbd3fd87c`, `4906ecd0`, ideal |
| `mac.93ca3846.rom` | Macintosh Portable ROM | optional | no | `93ca3846.rom`, 262144, `79b468b33fc53f11e87e2e4b195aac981bf0c0a6`, `497348f8`, ideal |
| `mac.96645f9c.rom` | PowerBook 100 ROM | optional | no | `96645f9c.rom`, 262144, `7f3acf40b1f63612de2314a2e9fcfeafca0711fc`, `29ac7ee9`, ideal |
| `mac.pmuv1.bin` | Macintosh Portable and PowerBook 100 power manager ROM | optional | no | `pmuv1.bin`, 6144, `29d2fca7426c31f2b9334832ed3d257974a61bb1`, `01dae148`, ideal |
| `mac.420dbff3.rom` | Macintosh Quadra 700 ROM | optional | no | `420dbff3.rom`, 1048576, `7a8ee468d16e64f2ad10cb8d1a45e6f07cc9e212`, `88ea2081`, ideal |
| `mac.341-0476_ue2-hh.bin` | Macintosh LC II ROM, first byte | optional | no | `341-0476_ue2-hh.bin`, 131072, `e4e8c883d7f2e002a3f7b7aefaa3840991e57025`, `0c3b0ce4`, ideal |
| `mac.341-0475_ud2-mh.bin` | Macintosh LC II ROM, second byte | optional | no | `341-0475_ud2-mh.bin`, 131072, `0b82d8fac570270db9774f6254017d28611ae756`, `7b013595`, ideal |
| `mac.341-0474_uc2-ml.bin` | Macintosh LC II ROM, third byte | optional | no | `341-0474_uc2-ml.bin`, 131072, `876850df61d0233c1dd3c00d48d8d6690186b164`, `2ff2f52b`, ideal |
| `mac.341-0473_ub2-ll.bin` | Macintosh LC II ROM, fourth byte | optional | no | `341-0473_ub2-ll.bin`, 131072, `bb5104110507ca543d106f11c6061245fd90c1a7`, `8843c37c`, ideal |

## Apple IIGS (`apple2gs`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `apple2gs.rom00` | Apple IIGS ROM 00 | optional | no | `342-0077-a`, 131072, `ff0c245dd0732ec4413a934fd80efc2defd8a8e3`, `dfbdd97b`, ideal |
| `apple2gs.rom01` | Apple IIGS ROM 01 | optional | no | `342-0077-b`, 131072, `e4fc7560b69d062cb2da5b1ffbe11cd1ca03cc37`, `42f124b0`, ideal |
| `apple2gs.rom03.fc` | Apple IIGS ROM 03, banks $FC-$FD | optional | no | `341-0728`, 131072, `c0f4704233ead14cb8e1e8a68fbd7063c56afd27`, `8d410067`, ideal |
| `apple2gs.rom03.fe` | Apple IIGS ROM 03, banks $FE-$FF | optional | no | `341-0748`, 131072, `c70576869deec92ca82c78438b1d5c686eac7480`, `18190283`, ideal |
| `apple2gs.adb01` | Apple IIGS ADB microcontroller (ROM 00 and 01) | optional | no | `341s0345.bin`, 3072, `97e421f5247c00a0ca34cd08b6209df573101480`, `48cd5779`, ideal |
| `apple2gs.adb03` | Apple IIGS ADB microcontroller (ROM 03) | optional | no | `341s0632-2.bin`, 4096, `141d18c36a617ab9dce668445440d34354be0672`, `e1c11fb0`, ideal |
| `apple2gs.characters` | Mega II characters, eight languages | optional | no | `344s0047.bin`, 16384, `5a5a77c8ec45632aea1a57cd9c9257f7f6e44668`, `2d541944`, ideal |
| `apple2gs.characters.us` | Mega II characters, US only | optional | no | `apple2gs.chr`, 4096, `34e2443e2ef960a36c047a09ed5a93f471797f89`, `91e53cd8`, ideal |

## Robotron Z 1013 (`z1013`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `z1013.mon_202` | Z 1013: Monitor 2.02 | optional | no | `Monitor 2.02`, 2048, `c3a45ea5cc4da2b7c270068ba1e2d75916960709`, `5884edab`, ideal |
| `z1013.mon_a2` | Z 1013: Monitor A.2 | optional | no | `Monitor A.2`, 2048, `97e158f589198cb96aae1567ee0aa6e47824027e`, `98b19b10`, ideal |
| `z1013.mon_jm` | Z 1013: Z1013-OS, J. Müller 1990-1992 | optional | no | `Z1013-OS, J. Müller 1990-1992`, 2048, `b52ccb557c41c96bace7db4c4f5031a0cd736168`, `186d2888`, ideal |
| `z1013.mon_k7659` | Z 1013: Z1013+K7659/2.028 RB | optional | no | `Z1013+K7659/2.028 RB`, 4096, `0bcd20338cf0706b384f40901b7f8498c6f6c320`, `b3d88c45`, ideal |
| `z1013.mon_k7652` | Z 1013: Z1013+K7652/2.028 RB | optional | no | `Z1013+K7652/2.028 RB`, 4096, `f0847399502b38a73ad26b38ee2d85ba04ab85ec`, `a1625fce`, ideal |
| `z1013.mon_k7669` | Z 1013: Z1013+ALPHA/2.028 RB | optional | no | `Z1013+ALPHA/2.028 RB`, 4096, `0b8500320d464469868a6b48db31105f34710c41`, `09cd2a7a`, ideal |
| `z1013.mon_s6009` | Z 1013: Z1013+S6009/2.028 RB | optional | no | `Z1013+S6009/2.028 RB`, 4096, `ce2e69af5378d39284e8b3be23da50416a0b0fbe`, `b37faeed`, ideal |
| `z1013.font` | Z 1013 character ROM | **required** | no | `Z 1013 character ROM`, 2048, `8b197a51c070efeba173d10be197bd41e764358c`, `7023088f`, ideal |
| `z1013.font2` | Z 1013 second character ROM (the 64-character board) | optional | no | `Z 1013 second character ROM`, 2048, `d0b9b0751cc1e91be731547f6442c649b6dd6979`, `2dc96f9c`, ideal |

## Specialist (`specialist`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `specialist.monitor2_1` | Specialist: Monitor 2 (1987), ROM 1 | **required** | no | `Specialist: Monitor 2 (1987), ROM 1`, 2048, `66ba2ef9eac14a5c0df510224ea25fd5745399cd`, `52abde77`, ideal |
| `specialist.monitor2_2` | Specialist: Monitor 2 (1987), ROM 2 | **required** | no | `Specialist: Monitor 2 (1987), ROM 2`, 2048, `1c322591b4e5c8b01b81362c6801aa6fd9fc1492`, `c425f719`, ideal |
| `specialist.monitor2_3` | Specialist: Monitor 2 (1987), ROM 3 | **required** | no | `Specialist: Monitor 2 (1987), ROM 3`, 2048, `1585f354719c25e1f59c7cb8b3a3f5d309a7e8fb`, `d804aeba`, ideal |
| `specialist.monitor2_1c` | Specialist: Monitor 2 for the colour board, ROM 1 | optional | no | `Specialist: Monitor 2 for the colour board, ROM 1`, 2048, `0c912a25220de8c5135e16c443e4796e6bb6f805`, `8cebb1b5`, ideal |
| `specialist.monitor2_2r` | Specialist: Monitor 2 with the ROM disk's loader, ROM 2 | optional | no | `Specialist: Monitor 2 with the ROM disk's loader, ROM 2`, 2048, `232341755ae794f8aab4f6181c8d499a66016af2`, `7bd3d476`, ideal |
| `specialist.monitor1` | Specialist: Monitor 1 (1985) | optional | no | `Specialist: Monitor 1 (1985)`, 4096, `345cd1410fbca8f75421d12d1419f27f81cd35d6`, `217414bd`, ideal |
| `specialist.pzu1` | Specialist: Monitor 1 and BASIC, ROM 1 | optional | no | `Specialist: Monitor 1 and BASIC, ROM 1`, 2048, `6c6a29d4340b0b1230c708f9c04ff2ed1c012a76`, `62de741d`, ideal |
| `specialist.pzu2` | Specialist: Monitor 1 and BASIC, ROM 2 | optional | no | `Specialist: Monitor 1 and BASIC, ROM 2`, 2048, `872ae5a7c3496d4404cdd577caa2236424016c66`, `49937e13`, ideal |
| `specialist.pzu3` | Specialist: Monitor 1 and BASIC, ROM 3 | optional | no | `Specialist: Monitor 1 and BASIC, ROM 3`, 2048, `8101fe924386f38c10ef929e6dea5a83fcf34600`, `dc817a08`, ideal |
| `specialist.pzu4` | Specialist: Monitor 1 and BASIC, ROM 4 | optional | no | `Specialist: Monitor 1 and BASIC, ROM 4`, 2048, `3a27b5dbc6561ea7af5fb30513dc83ec64f1d94c`, `6793ba23`, ideal |
| `specialist.pzu5` | Specialist: Monitor 1 and BASIC, ROM 5 | optional | no | `Specialist: Monitor 1 and BASIC, ROM 5`, 2048, `3a0818cb8f36c2c5a9b9916669538ad1702a7710`, `13a1a0dc`, ideal |
| `specialist.m1` | Specialist: Specialist M, ROM 1 | optional | no | `Specialist: Specialist M, ROM 1`, 2048, `dbe212dcd377cb8cd16000516cd4b3b760ce779e`, `61e94485`, ideal |
| `specialist.m2` | Specialist: Specialist M, ROM 2 | optional | no | `Specialist: Specialist M, ROM 2`, 2048, `9d139eaa6ca6b241fa9fac94ede72abb56d83674`, `83d76815`, ideal |
| `specialist.m3` | Specialist: Specialist M, ROM 3 | optional | no | `Specialist: Specialist M, ROM 3`, 2048, `b43811d058d818f8c1cee59b405b515f96958656`, `2121ad65`, ideal |
| `specialist.m4` | Specialist: Specialist M, ROM 4 | optional | no | `Specialist: Specialist M, ROM 4`, 2048, `bd1174c384b04a40dfcaa35aa373c5070304f37b`, `8bf8218e`, ideal |
| `specialist.lik` | Specialist: Lik, first version | optional | no | `Specialist: Lik, first version`, 12288, `f90b009ec9d3303bbda228714dd24de057e744b6`, `705bb3a0`, ideal |
| `specialist.lik2` | Specialist: Lik, second version | optional | no | `Specialist: Lik, second version`, 12288, `a85b4fc33b1ea96a1b8fe0c791f1aab8e967bb44`, `71820e43`, ideal |
| `specialist.ramfos` | Specialist: Specialist MX: RAMFOS | optional | no | `Specialist: Specialist MX: RAMFOS`, 47104, `c79888449f8a605267ec3e10dcc8e6e6f43b3a95`, `db68f9b1`, ideal |
| `specialist.bios440` | Specialist: Specialist MX: BIOS 4.40 and NC | optional | no | `Specialist: Specialist MX: BIOS 4.40 and NC`, 12288, `20e5e53eb45729a24c1c7c63e114dbd14e3c4184`, `83e19df4`, ideal |
| `specialist.nc` | Specialist: Specialist MX: BIOS 4.40 and NC, 64K image | optional | no | `Specialist: Specialist MX: BIOS 4.40 and NC, 64K image`, 65536, `d7daa7fe14cd8e0c6f87fd6453ec3e94ea2c259f`, `5d04c522`, ideal |

## PK-01 Lviv (`lviv`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `lviv.rom` | PK-01 Lviv BASIC: Production, first version | **required** | no | `PK-01 Lviv BASIC: Production, first version`, 16384, `74e067493b2b7d9ab17333202009a1a4f5e460fd`, `44a347d9`, ideal |
| `lviv.rom2` | PK-01 Lviv BASIC: Production, second version | optional | no | `PK-01 Lviv BASIC: Production, second version`, 16384, `b225f3542b029d767b7db9dce562e8a3f77f92a2`, `551622f5`, ideal |
| `lviv.prototype` | PK-01 Lviv BASIC: Prototype | optional | no | `PK-01 Lviv BASIC: Prototype`, 16384, `c7dc2bdb02400e6b5cdcc50040eb06f506a7ed84`, `f171c282`, ideal |

## Microkey Primo (`primo`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `primo.b64` | Primo B-64 ROM | **required** | no | `Primo B-64 ROM`, 16384, `a77e42e97402e601b78ab3751eac1e85d0bbb4a0`, `cea28188`, ideal |
| `primo.b64cdos` | Primo B-64 ROM with CDOS | optional | no | `Primo B-64 ROM with CDOS`, 16384, `c090c3430cdf19eed8363377b981e1c21a4ed169`, `73305e4d`, ideal |
| `primo.b48` | Primo B-48 ROM | optional | no | `Primo B-48 ROM`, 16384, `ab9413aa9d7749d30a486da00bc8c6d178a2172c`, `df3d2a57`, ideal |
| `primo.b32` | Primo B-32 ROM | optional | no | `Primo B-32 ROM`, 16384, `b74961dba008a1a6f15a22ddbd1b89acd7e286c2`, `f594d2bb`, ideal |
| `primo.a32_1` | Primo A-32 ROM, part 1 | optional | no | `Primo A-32 ROM, part 1`, 4096, `bf6e41b6b36a2556a50065e9acfd8cd57968f039`, `4e91c1a4`, ideal |
| `primo.a48_1` | Primo A-48 ROM, part 1 | optional | no | `Primo A-48 ROM, part 1`, 4096, `f2fd6fac4f9bc57c646efe40281758bb7c3f56e1`, `7de6ad6f`, ideal |
| `primo.a64_1` | Primo A-64 ROM, part 1 | optional | no | `Primo A-64 ROM, part 1`, 4096, `e9ce16f90d9a799a26a9cef09d9ee6a6d7749484`, `6a7a9b9b`, ideal |
| `primo.a32_2` | Primo A ROM, part 2 | optional | no | `Primo A ROM, part 2`, 4096, `df75bd7774969cabb062e50da6004f2efbde489e`, `81a8a0fb`, ideal |
| `primo.a32_3` | Primo A ROM, part 3 | optional | no | `Primo A ROM, part 3`, 4096, `743c76121f5b9e1eab35c8c00797311f58da5243`, `a97de2f5`, ideal |
| `primo.a32_4` | Primo A-32 ROM, part 4 | optional | no | `Primo A-32 ROM, part 4`, 4096, `9ae1c06531edf20c14ba47e78c0747dd2a92612a`, `70f84bc8`, ideal |
| `primo.a48_4` | Primo A-48 and A-64 ROM, part 4 | optional | no | `Primo A-48 and A-64 ROM, part 4`, 4096, `4a98ff7502f1236445250d6b4e1c34850734350e`, `e4d0c452`, ideal |
| `primo.c64_1` | Primo C-64 ROM, part 1 | optional | no | `Primo C-64 ROM, part 1`, 4096, `af5c73f6d0f7a987c4f082a5cb69e3f016127d57`, `c22290ea`, ideal |
| `primo.c64_2` | Primo C-64 ROM, part 2 | optional | no | `Primo C-64 ROM, part 2`, 4096, `589dbdb7c43ca7ca29ed1e56e080adf8c069e407`, `0756b56e`, ideal |
| `primo.c64_3` | Primo C-64 ROM, part 3 | optional | no | `Primo C-64 ROM, part 3`, 4096, `b547fd270d3413400bc800f5b7ea9153b7a59bff`, `fc56e0af`, ideal |
| `primo.c64_4` | Primo C-64 ROM, part 4 | optional | no | `Primo C-64 ROM, part 4`, 4096, `792cc71d8f89eb447f94aded5afc70d626a26030`, `3770e3e6`, ideal |
| `primo.1541ii` | Commodore 1541-II DOS ROM | optional | no | `1541-II DOS 251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `primo.1541.c000` | Commodore 1541 DOS ROM ($C000) | optional | no | `1541 DOS 325302-01`, 8192, `8e0547430135ba462525c224e76356bd3d430f11`, `29ae9752`, ideal |
| `primo.1541.e000` | Commodore 1541 DOS ROM ($E000) | optional | no | `1541 DOS 901229-05`, 8192, `f5d60777440829e46dc91285e662ba072acd2d8b`, `361c9f37`, ideal<br>`1541 DOS 901229-03`, 8192, `03d17bd745066f1ead801c5183ac1d3af7809744`, `9126e74a`, acceptable |

## Orion-128 (`orion128`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `orion128.m2` | Orion-128: Monitor 2 | **required** | no | `Orion-128: Monitor 2`, 2048, `caf86918629be951fe698cddcdf4589f07e2fb96`, `2025c234`, ideal |
| `orion128.m2_2` | Orion-128: Monitor 2.2 | optional | no | `Orion-128: Monitor 2.2`, 2048, `7c6de67127fae5869281449de1c503597c0c058e`, `fc662351`, ideal |
| `orion128.ms7007` | Orion-128: Monitor 2 for the MS 7007 keyboard | optional | no | `Orion-128: Monitor 2 for the MS 7007 keyboard`, 2048, `8f9a42c3e09684718fe4121a8408e7860129d26f`, `c6174ba3`, ideal |
| `orion128.m34z` | Orion-128: Z80 monitor 3.4 | optional | no | `Orion-128: Z80 monitor 3.4`, 2048, `476c1c0b88e5efb582292eebec15e24d054c8851`, `787c3903`, ideal |
| `orion128.m35z` | Orion-128: Z80 monitor 3.5 | optional | no | `Orion-128: Z80 monitor 3.5`, 2048, `64a77f22119d40c9b18b64d78ad12acc6fff9efb`, `9368b38f`, ideal |
| `orion128.m33z` | Orion-128: Z80 monitor 3.3 | optional | no | `Orion-128: Z80 monitor 3.3`, 2048, `088cd9ed05f0dda4fa0a005c609208d9f57ad3d9`, `f404032d`, ideal |
| `orion128.m32z` | Orion-128: Z80 monitor 3.2 | optional | no | `Orion-128: Z80 monitor 3.2`, 2048, `6b0b2bfc515a80e7caf72c3c33cf2dcf192d4711`, `4ec3f012`, ideal |
| `orion128.m31z` | Orion-128: Z80 monitor 3.1 | optional | no | `Orion-128: Z80 monitor 3.1`, 2048, `338ff95497c820338f7f79c75f65bc540a5541c4`, `007c6dc6`, ideal |
| `orion128.peter` | Orion-128: Z80 monitor, Peterburg 1991 | optional | no | `Orion-128: Z80 monitor, Peterburg 1991`, 2048, `c7f1e074e58ad1c1799cf522161b4f4cffa5aefa`, `df9b1d8c`, ideal |
| `orion128.m35zms` | Orion-128: Z80 monitor 3.5 for the MS 7007 keyboard | optional | no | `Orion-128: Z80 monitor 3.5 for the MS 7007 keyboard`, 2048, `fbe9514adb3384aff146cbedd4fede37ce9591e1`, `f714ff37`, ideal |
| `orion128.m34zms` | Orion-128: Z80 monitor 3.4 for the MS 7007 keyboard | optional | no | `Orion-128: Z80 monitor 3.4 for the MS 7007 keyboard`, 2048, `ab1121092e61268d8162ed8a7d4fd081016a409a`, `0f87a80b`, ideal |
| `orion128.m32zms` | Orion-128: Z80 monitor 3.2 for the MS 7007 keyboard | optional | no | `Orion-128: Z80 monitor 3.2 for the MS 7007 keyboard`, 2048, `84d53fbc249938c56be76ee4e6ab297f0461835b`, `44cfd2ae`, ideal |
| `orion128.pro1_210` | Orion-128: Orion-Pro BIOS 2.10, ROM 1 | optional | no | `Orion-128: Orion-Pro BIOS 2.10, ROM 1`, 8192, `61c8a5ed596ce7e3fd32da920dcc80dc5375b421`, `8e1a0c78`, ideal |
| `orion128.pro2_210` | Orion-128: Orion-Pro BIOS 2.10, ROM 2 | optional | no | `Orion-128: Orion-Pro BIOS 2.10, ROM 2`, 65536, `601f3dd61db323407c4874fd7f23c10dccac0209`, `7cb7a49b`, ideal |
| `orion128.pro1_200` | Orion-128: Orion-Pro BIOS 2.00, ROM 1 | optional | no | `Orion-128: Orion-Pro BIOS 2.00, ROM 1`, 8192, `9884d43770b4c0fbeb519b96618b01957c0b8511`, `4fbe83cc`, ideal |
| `orion128.pro2_200` | Orion-128: Orion-Pro BIOS 2.00, ROM 2 | optional | no | `Orion-128: Orion-Pro BIOS 2.00, ROM 2`, 65536, `3e7e5d3ff9d2c683708928558e69aa62db877811`, `618aaeb7`, ideal |
| `orion128.pro1_100` | Orion-128: Orion-Pro BIOS 1.00, ROM 1 | optional | no | `Orion-128: Orion-Pro BIOS 1.00, ROM 1`, 8192, `b0c2e4fb5be5a74a7efa9bba14b746865122af1d`, `4fd6c408`, ideal |
| `orion128.pro2_100` | Orion-128: Orion-Pro BIOS 1.00, ROM 2 | optional | no | `Orion-128: Orion-Pro BIOS 1.00, ROM 2`, 32768, `169e2acac2d0b382e2d0a144da0af18bfa38db5c`, `370ffdca`, ideal |

## NEC PC-98 (`pc98`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pc98.characters` | character ROM (main_board_12f_d2364ec.bin) | **required** | no | `main_board_12f_d2364ec.bin`, 8192, `8dbd2f25daeed545ea2c74d849f0a209ceaf4dd7`, `11197271`, ideal |
| `pc98.kanji-even` | kanji ROM, even half (main_board_12h_231000.bin) | **required** | no | `main_board_12h_231000.bin`, 131072, `36c935c0f26c02a2b1ea46f5b6cd03fc11c7b003`, `ecc2c062`, ideal |
| `pc98.kanji-odd` | kanji ROM, odd half (main_board_10h_231000.bin) | **required** | no | `main_board_10h_231000.bin`, 131072, `85a18ad40e281e68071f91800201e43d78fb4f1c`, `91d78281`, ideal |
| `pc98.kanji-extra` | kanji ROM, the rest (main_board_8h_d23256ac.bin) | **required** | no | `main_board_8h_d23256ac.bin`, 32768, `cdab480ae0dad9d128e52afb15e6c0b2b122cc3f`, `62a32ba6`, ideal |
| `pc98.vm.1a` | PC-9801VM's BIOS ROM 1A (cpu_board_1a_23128e.bin) | **required** | no | `cpu_board_1a_23128e.bin`, 16384, `1ed318b774340bd532ef02ac02f39a012354dbf8`, `9965c914`, ideal |
| `pc98.vm.2a` | PC-9801VM's BIOS ROM 2A (cpu_board_2a_d23c256ec.bin) | **required** | no | `cpu_board_2a_d23c256ec.bin`, 32768, `e50ec5ae38f00dbfd156288dd42c7f2a2bf8bc35`, `3874970d`, ideal |
| `pc98.vm.3a` | PC-9801VM's BIOS ROM 3A (cpu_board_3a_23c256e.bin) | **required** | no | `cpu_board_3a_23c256e.bin`, 32768, `32acb7eee779a31838a17ce51b05a9a987af4099`, `4128276e`, ideal |
| `pc98.vm.4a` | PC-9801VM's BIOS ROM 4A (cpu_board_4a_d23128ec.bin) | **required** | no | `cpu_board_4a_d23128ec.bin`, 16384, `cc9584b8e56b391f103e9d559d397d0bc6d00b35`, `e7c24a70`, ideal |
| `pc98.ux.itf` | PC-9801UX's start-up ROM (itf_ux.rom) | optional | no | `itf_ux.rom`, 32768, `61bb210d64c7264be939b11df1e9cd14ffeee3c9`, `c7942563`, ideal |
| `pc98.ux.bios` | PC-9801UX's BIOS (bios_ux.rom) | optional | no | `bios_ux.rom`, 98304, `bfe458f671d90692104d0640730972ca8dc0a100`, `97375ca2`, acceptable |
| `pc98.us.rom` | PC-9801US's ROM (lrh8a00.bin) | optional | no | `lrh8a00.bin`, 524288, `01c805274ca943c1febedda5ad85ba532aac949c`, `a86d8cdb`, ideal |
| `pc98.fs.even` | PC-9801FS's ROM, even half (kqx01_00.bin) | optional | no | `kqx01_00.bin`, 131072, `9ae48fbe7b8ab7144e045e183ed88d2544d9a61c`, `4713d388`, ideal |
| `pc98.fs.odd` | PC-9801FS's ROM, odd half (kqx02_00.bin) | optional | no | `kqx02_00.bin`, 131072, `2ab0ae817e9abed984544c920182689127550ce3`, `f55e42d6`, ideal |
| `pc98.bx2.bank0` | PC-9801BX2's ROM, bank 0 (pc98bank0.bin) | optional | no | `pc98bank0.bin`, 32768, `cf8e6a5679cca7761481abef0ba4b35ead39efdb`, `bfd100cc`, acceptable |
| `pc98.bx2.bank1` | PC-9801BX2's ROM, bank 1 (pc98bank1.bin) | optional | no | `pc98bank1.bin`, 32768, `2c4fd27eb598f4b8a00f3e86941ba27007d58e47`, `d0562af8`, acceptable |
| `pc98.bx2.bank2` | PC-9801BX2's ROM, bank 2 (pc98bank2.bin) | optional | no | `pc98bank2.bin`, 32768, `9c31e8ac85d78fa779d6bbc2095557065294ec09`, `12818a14`, acceptable |
| `pc98.bx2.bank3` | PC-9801BX2's ROM, bank 3 (pc98bank3.bin) | optional | no | `pc98bank3.bin`, 32768, `c1022a3b2be4d2a1e43914df9e4605254e5f99d5`, `d0bda44e`, acceptable |
| `pc98.bx2.bank4` | PC-9801BX2's ROM, bank 4 (pc98bank4.bin) | optional | no | `pc98bank4.bin`, 32768, `12c8a166b8c6ebbef85568b67e1f098562883365`, `be8092f4`, acceptable |
| `pc98.bx2.bank5` | PC-9801BX2's ROM, bank 5 (pc98bank5.bin) | optional | no | `pc98bank5.bin`, 32768, `e23571273b7cad01aa116cb7414c5115a1093f85`, `4e32081e`, acceptable |
| `pc98.bx2.bank6` | PC-9801BX2's ROM, bank 6 (pc98bank6.bin) | optional | no | `pc98bank6.bin`, 32768, `cad47f09075ffe4f7b51bb937c9f716c709d4596`, `f878c160`, acceptable |
| `pc98.bx2.bank7` | PC-9801BX2's ROM, bank 7 (pc98bank7.bin) | optional | no | `pc98bank7.bin`, 32768, `ff9ee1c976a12b87851635ce8991ac4ad607675b`, `1bd6537b`, acceptable |
| `pc98.as.rom` | PC-9821As's ROM (mvs0100-1.bin) | optional | no | `mvs0100-1.bin`, 524288, `8c481dd0608d6c27235bc88bd77e345628dc28a1`, `ca37b631`, ideal |
| `pc98.ce2.itf` | PC-9821Ce2's start-up ROM (itf_ce2.rom) | optional | no | `itf_ce2.rom`, 32768, `9bca7d5116788776ed0f297bccb4dfc485379b41`, `273e9e88`, acceptable |
| `pc98.ce2.bios` | PC-9821Ce2's BIOS (bios_ce2.rom) | optional | no | `bios_ce2.rom`, 98304, `910fae6763c0cd59b3957b6cde479c72e21f33c1`, `76affd90`, acceptable |
| `pc98.ce2.ide` | PC-9821's IDE BIOS (d8000.rom) | optional | no | `d8000.rom`, 32768, `d0dead41c5b763008a4d777aedddce651eb6dcbb`, `5dda57cc`, acceptable |
| `pc98.sound26` | PC-9801-26's sound BIOS (sound.rom) | optional | no | `sound.rom`, 16384, `e09c54152c8093e1724842c711aed6417169db23`, `80eabfde`, ideal |
| `pc98.sound26k-even` | PC-9801-26K's sound BIOS, even half (26k_wyka01_00.bin) | optional | no | `26k_wyka01_00.bin`, 8192, `f3cdef94e9fee116cf4a9b54881e77c6cd903815`, `f071bf69`, ideal |
| `pc98.sound26k-odd` | PC-9801-26K's sound BIOS, odd half (26k_wyka02_00.bin) | optional | no | `26k_wyka02_00.bin`, 8192, `5d47edae49aad591f139d5599fe04b61aefd5ecd`, `eaa01052`, ideal |
| `pc98.sound86` | PC-9801-86's sound BIOS (sound_rx.rom) | optional | no | `sound_rx.rom`, 16384, `d5dbc4fea3b8367024d363f5351baecd6adcd8ef`, `fe9f57f2`, acceptable |
| `pc98.speakboard-even` | Speak Board's sound BIOS, even half (spb lh5764 ic22_green.bin) | optional | no | `spb lh5764 ic22_green.bin`, 8192, `3def9ee386ab6c31436888261bded042cd64a0eb`, `a7925ced`, acceptable |
| `pc98.speakboard-odd` | Speak Board's sound BIOS, odd half (spb lh5764 ic21_pink.bin) | optional | no | `spb lh5764 ic21_pink.bin`, 8192, `ae88e45d411bf5de1cb42689b12b6fca0146c586`, `5bcefa1f`, acceptable |
| `pc98.rhythm` | YM2608's rhythm ROM (ym2608_ym2608_adpcm_rom.bin) | optional | no | `ym2608_ym2608_adpcm_rom.bin`, 8192, `50b6c3e288eaa12ad275d4f323267bb72b0445df`, `23c9e0d8`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## NEC PC-88VA (`pc88va`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pc88va.va2.rom00` | PC-88VA2's ROM 0 (varom00_va2.rom) | **required** | no | `varom00_va2.rom`, 524288, `bcaea28c58816602ca1e8290f534360f1ca03fe8`, `98c9959a`, ideal |
| `pc88va.va2.rom08` | PC-88VA2's ROM 0, upper banks (varom08_va2.rom) | **required** | no | `varom08_va2.rom`, 131072, `47e5f89f8b0ce18ff8d5d7b7aef8ca0a2a8e3345`, `eef6d4a0`, ideal |
| `pc88va.va2.rom1` | PC-88VA2's ROM 1 (varom1_va2.rom) | **required** | no | `varom1_va2.rom`, 131072, `dd4f4521bfbb068f15ab3bcdb8d47c7d82b9d1d4`, `7e767f00`, ideal |
| `pc88va.va2.font` | PC-88VA2's characters (vafont_va2.rom) | **required** | no | `vafont_va2.rom`, 327680, `a0227d1fbc2da5db4b46d8d2c7e7a9ac2d91379f`, `b40d34e4`, ideal |
| `pc88va.va2.dictionary` | PC-88VA2's dictionary (vadic_va2.rom) | **required** | no | `vadic_va2.rom`, 524288, `3665db538598abb45d9dfe636423e6728a812b12`, `a6108f4d`, ideal |
| `pc88va.va.rom00` | PC-88VA's ROM 0 (varom00.rom) | optional | no | `varom00.rom`, 524288, `1266ba969959ff25433ecc900a2caced26ef1a9e`, `8a853b00`, ideal |
| `pc88va.va.rom08` | PC-88VA's ROM 0, upper banks (varom08.rom) | optional | no | `varom08.rom`, 131072, `7e6591cd465cbb35d6d3446c5a83b46d30fafe95`, `154803cc`, ideal |
| `pc88va.va.rom1` | PC-88VA's ROM 1 (varom1.rom) | optional | no | `varom1.rom`, 131072, `54536dc03238b4668c8bb76337efade001ec7826`, `0783b16a`, ideal |
| `pc88va.va.font` | PC-88VA's characters (vafont.rom) | optional | no | `vafont.rom`, 327680, `196b3d5b7407cb4f286ffe5c1e34ebb1f6905a8c`, `faf7c466`, ideal |
| `pc88va.va.dictionary` | PC-88VA's dictionary (vadic.rom) | optional | no | `vadic.rom`, 524288, `5ba1f3578d0aaacdaf7194a80e6d520c81ae55fb`, `f913c605`, ideal |
| `pc88va.disk_unit` | Disk unit ROM (vasubsys.rom, or the PC-8801MA's pc80s31k_ma_disk.rom) | **required** | no | `vasubsys.rom`, 8192, `a9375aa480f85e1422a0e1385acb0ea170c5c2e0`, `08962850`, ideal<br>`pc80s31k_ma_disk.rom`, 8192, `79e9c0786a14142f7a83690bf41fb4f60c5c1004`, `a222ecf0`, ideal |
| `pc88va.rhythm` | YM2608's rhythm ROM (ym2608_ym2608_adpcm_rom.bin) | optional | no | `ym2608_ym2608_adpcm_rom.bin`, 8192, `50b6c3e288eaa12ad275d4f323267bb72b0445df`, `23c9e0d8`, ideal |

## Fujitsu FM Towns (`fmtowns`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `fmtowns.system` | model 1 and 2 system ROM (fmt_sys.rom) | **required** | no | `fmt_sys.rom`, 262144, `15d9cc705f3534fe97a2386e4d4848a1602cc534`, `53319e23`, ideal |
| `fmtowns.dos` | model 1, 2 and HR DOS ROM (fmt_dos.rom) | **required** | no | `fmt_dos.rom`, 524288, `57fd146478226f7f215caf63154c763a6d52165e`, `112872ee`, ideal |
| `fmtowns.dictionary` | model 1 and 2 dictionary ROM (fmt_dic.rom) | **required** | no | `fmt_dic.rom`, 524288, `3959c4c6be540252cabea06847bcd408f1911cfb`, `b314c659`, ideal |
| `fmtowns.font` | model 1 and 2 font ROM (fmt_fnt.rom) | **required** | no | `fmt_fnt.rom`, 262144, `fa5f7a18060afa35678dcbdc3589a1455aba26dc`, `955c6b75`, ideal |
| `fmtowns.system-ux` | UX system ROM (fmt_sys_a.rom) | optional | no | `fmt_sys_a.rom`, 262144, `be21404098b23465d24c4201a81c96ac01aff7ab`, `92f3fa67`, ideal |
| `fmtowns.dos-ux` | UX DOS ROM (fmt_dos_a.rom) | optional | no | `fmt_dos_a.rom`, 524288, `a7e97b25ff72b14121146137db8b45d6c66af2ae`, `22270e9f`, ideal |
| `fmtowns.dictionary-2` | UX and HR dictionary ROM (fmt_dic.rom) | optional | no | `fmt_dic.rom`, 524288, `7564020dba71deee27184824b84dbbbb7c72aa4e`, `82d1daa2`, ideal |
| `fmtowns.font-2` | UX and HR font ROM (fmt_fnt.rom) | optional | no | `fmt_fnt.rom`, 262144, `a216482ea3162f348fcf77fea78e0b2e4288091a`, `dd6fd544`, ideal |
| `fmtowns.system-hr` | HR system ROM (fmthr_sys.rom) | optional | no | `fmthr_sys.rom`, 262144, `a4ebf2e247a8e15a5f1ff003b657bbe3a67203d8`, `8aeff982`, ideal |
| `fmtowns.marty-1` | Marty ROM 1 (mrom.m36) | optional | no | `mrom.m36`, 2097152, `5721c5f9657c570638352fa9acac57fa8d0b94bd`, `9c0c060c`, ideal |
| `fmtowns.marty-2` | Marty ROM 2 (mrom.m37) | optional | no | `mrom.m37`, 2097152, `e273b5fa618373bdf7536495cd53c8aac1cce9a5`, `fb66bb56`, ideal |

## IBM PC (`ibmpc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ibmpc.characters` | display adapters' character generator (5788005) | **required** | no | `5788005.u33`, 8192, `c2a8b10808bf51a3c123ba3eb1e9dd608231916f`, `0bf56d70`, ideal |
| `ibmpc.5150-bios-1982` | PC BIOS of 27 October 1982 (1501476) | **required** | no | `1501476.u33`, 8192, `40fce6a94dda4328a8b608c7ae2f39d1dc688af4`, `e88792b3`, ideal |
| `ibmpc.5150-basic11-f6` | PC BASIC C1.1, first ROM (5000019) | **required** | no | `5000019.u29`, 8192, `64769b7a8b60ffeefa04e4afbec778069a2840c9`, `80d3cf5d`, ideal |
| `ibmpc.5150-basic11-f8` | PC BASIC C1.1, second ROM (5000021) | **required** | no | `5000021.u30`, 8192, `082ae803994048e225150f771794ca305f73d731`, `673a4acc`, ideal |
| `ibmpc.5150-basic11-fa` | PC BASIC C1.1, third ROM (5000022) | **required** | no | `5000022.u31`, 8192, `c9e0529470edf04da093bb8c8ae2536c688c1a74`, `aac3fc37`, ideal |
| `ibmpc.5150-basic11-fc` | PC BASIC C1.1, fourth ROM (5000023) | **required** | no | `5000023.u32`, 8192, `5134dd64721cbf093d059ee5d3fd09c7f86604c7`, `3062b3fc`, ideal |
| `ibmpc.5150-bios-1981-10` | PC BIOS of 19 October 1981 (5700671) | optional | no | `5700671.u33`, 8192, `bdb06f846c4768f39eeff7e16b6dbff8cd2117d2`, `b7d4ec46`, ideal |
| `ibmpc.5150-bios-1981-04` | PC BIOS of 24 April 1981 (5700051) | optional | no | `5700051.u33`, 8192, `f046058faa016ad13aed5a082a45b21dea43d346`, `12d33fb8`, ideal |
| `ibmpc.5150-basic10-f6` | PC BASIC C1.0, first ROM (5700019) | optional | no | `5700019.u29`, 8192, `7a5db95370194c73b7921f2d69267268c69d2511`, `b59e8f6c`, ideal |
| `ibmpc.5150-basic10-f8` | PC BASIC C1.0, second ROM (5700027) | optional | no | `5700027.u30`, 8192, `ca2f126ba69c1613b7b5a4137d8d8cf1db36a8e6`, `bfff99b8`, ideal |
| `ibmpc.5150-basic10-fa` | PC BASIC C1.0, third ROM (5700035) | optional | no | `5700035.u31`, 8192, `89af8138185938c3da3386f97d3b0549a51de5ef`, `9fe4ec11`, ideal |
| `ibmpc.5150-basic10-fc` | PC BASIC C1.0, fourth ROM (5700043) | optional | no | `5700043.u32`, 8192, `22fe58bc853ffd393d5e2f98defda7456924b04f`, `ea2794e6`, ideal |
| `ibmpc.5160-bios-1982` | XT BIOS of 8 November 1982, with part of BASIC (1501512) | optional | no | `1501512.u18`, 32768, `6bac726d8d033491d52507278aa388ec04cf8b7e`, `79522c3d`, ideal |
| `ibmpc.5160-basic-1982` | XT BASIC of 1982 (5000027) | optional | no | `5000027.u19`, 32768, `2aa781a698a21c332398d9bc8503d4f580df0a05`, `fc982309`, ideal |
| `ibmpc.5160-bios-1986` | XT BIOS of 9 May 1986, with part of BASIC (62X0890) | optional | no | `62x0890.u18`, 32768, `daa61762d3afdd7262e34edf1a3d2df9a05bcebb`, `4f417635`, ideal |
| `ibmpc.5160-basic-1986` | XT BASIC of 1986 (68X4370) | optional | no | `68x4370.u19`, 32768, `045e27a70407d89b7956ecae4d275bd2f6b0f8e2`, `758ff036`, ideal |
| `ibmpc.fixed-disk-wd` | Western Digital WD1002A-WX1's Super BIOS | optional | no | `wdbios.rom`, 8192, `601d7ceab282394ebab50763c267e915a6a2166a`, `8e9e2bd4`, ideal |
| `ibmpc.fixed-disk-ibm-1982` | IBM Fixed Disk Adapter BIOS of 1982 (5000059, 6359121) | optional | no | `IBM_XEBEC_5000059_1982.BIN`, 8192, `6691be4f6a8d690c696ad8b259708d3e7e87ad89`, `03e0ee9a`, ideal |
| `ibmpc.fixed-disk-ibm-1985` | IBM Fixed Disk Adapter BIOS of 1985 (62X0822) | optional | no | `IBM_XEBEC_62X0822_1985.BIN`, 8192, `889110955607c9f1d87c99d117c306f808c2bfaf`, `fbbcf7bc`, ideal |
| `ibmpc.landmark` | Supersoft/Landmark diagnostics 1.2 for the PC and XT | optional | no | `Supersoft_PCXT_32KB.bin`, 32768, `6691d33f43eddd3b0a6269ef985f5be8705ba55f`, `d3603216`, ideal |
| `ibmpc.pcjr-bios` | PCjr BIOS, with cassette BASIC and diagnostics | optional | no | `bios.rom`, 65536, `1f5f7013f18c08ff50d7942e76c4fbd782412414`, `31e3a7aa`, ideal |
| `ibmpc.pcjr-characters` | PCjr character generator | optional | no | `cga.chr`, 4096, `ed08559ce2d7f97f68b9f540bddad5b6295294dd`, `42009069`, ideal |
| `ibmpc.1000sx-bios` | Tandy 1000 SX BIOS (8040328) | optional | no | `8040328.u41`, 32768, `e79a9ed9e885736e30d9b135557f0e596ce5a70b`, `4e2b9f0b`, ideal |
| `ibmpc.1000hx-bios` | Tandy 1000 HX BIOS 02.00.00, with MS-DOS | optional | no | `v020000.u12`, 131072, `976af8c04c3f6fde14d7047f6521d302bdc2d017`, `6f3acd80`, ideal |
| `ibmpc.1000tx-bios` | Tandy 1000 TX BIOS 01.03.00 | optional | no | `t1000tx.bin`, 32768, `0b07e87f6843393f7d4ca4634b832b0c0bec304e`, `9b34765c`, ideal |
| `ibmpc.1000tl-rom-even` | Tandy 1000 TL ROM 01.04.02 with MS-DOS and DeskMate, even addresses (8079037) | optional | no | `8079037.u55`, 262144, `91422085ef541fefede8fcc9a454d0538298d087`, `869dd92e`, ideal |
| `ibmpc.1000tl-rom-odd` | Tandy 1000 TL ROM 01.04.02 with MS-DOS and DeskMate, odd addresses (8079038) | optional | no | `8079038.u57`, 262144, `9416e85cfcf04b18afc2efb8021a1ed79357ad33`, `9520db5b`, ideal |
| `ibmpc.1000sl2-rom-even` | Tandy 1000 SL/2 ROM 01.04.04 with MS-DOS and DeskMate, even addresses (8079047) | optional | no | `8079047.hu1`, 262144, `7deb71f14c2c418400b639d60066ab61b7e9df32`, `c773ec0e`, ideal |
| `ibmpc.1000sl2-rom-odd` | Tandy 1000 SL/2 ROM 01.04.04 with MS-DOS and DeskMate, odd addresses (8079048) | optional | no | `8079048.hu2`, 262144, `10f1a7204f69b82a18bc94a3010c9660aec0c802`, `0f3e6586`, ideal |
| `ibmpc.tandy-characters` | Tandy 1000 character generator (8079027) | optional | no | `8079027.u31`, 16384, `b63da2a656b6c0a8a32f2be8bdcb51aed983a450`, `33d64a11`, ideal |
| `ibmpc.pc1512-bios-1987-even` | Amstrad PC1512 BIOS of 1987, even addresses (40044) | optional | no | `40044v2.ic132`, 8192, `b12fd73cfc35a240ed6da4dcc4b6c9910be611e0`, `1aec54fa`, ideal |
| `ibmpc.pc1512-bios-1987-odd` | Amstrad PC1512 BIOS of 1987, odd addresses (40043) | optional | no | `40043v2.ic129`, 8192, `c376fd1ad23025081ae16c7949e88eea7f56e1bb`, `d2d4d2de`, ideal |
| `ibmpc.pc1512-bios-1986-even` | Amstrad PC1512 BIOS of 1986, even addresses (40044) | optional | no | `40044.ic132`, 8192, `7781d4717917262805d514b331ba113b1e05a247`, `f72f1582`, ideal |
| `ibmpc.pc1512-bios-1986-odd` | Amstrad PC1512 BIOS of 1986, odd addresses (40043) | optional | no | `40043.ic129`, 8192, `74002f5cc542df442eec9e2e7a18db3598d8c482`, `668fcc94`, ideal |
| `ibmpc.pc1512-characters` | Amstrad PC1512 character generator (40078) | optional | no | `40078.ic127`, 8192, `bc8dc4dcedeea5bc1c04986b1f105ad93cb2ebcd`, `ae9c0d04`, ideal |
| `ibmpc.pc1640-bios-8809-even` | Amstrad PC1640 BIOS of week 9 of 1988, even addresses (40044-1) | optional | no | `40044-1 8809.ic132`, 8192, `a055ea7e933d137623c22fe24004e870653c7952`, `f1c074f3`, ideal |
| `ibmpc.pc1640-bios-8809-odd` | Amstrad PC1640 BIOS of week 9 of 1988, odd addresses (40043-1) | optional | no | `40043-1 8809.ic129`, 8192, `447eff2057e682e51b1c7593cb6fad0e53879fa8`, `e40a1513`, ideal |
| `ibmpc.pc1640-bios-88xx-even` | Amstrad PC1640 BIOS of 1988, version 3.1, even addresses (40044) | optional | no | `40044 88xx.ic132`, 8192, `e21ae524d5b4d00696d293dbd4fe4d7bca22e277`, `6090f782`, ideal |
| `ibmpc.pc1640-bios-88xx-odd` | Amstrad PC1640 BIOS of 1988, version 3.1, odd addresses (40043) | optional | no | `40043 88xx.ic129`, 8192, `dde1a46c8f83e413d7070f1356fc91b9f595a8b6`, `9219d0aa`, ideal |
| `ibmpc.pc1640-bios-8738-even` | Amstrad PC1640 BIOS of week 38 of 1987, even addresses (40044) | optional | no | `40044 8738.ic132`, 8192, `eea4a8836f966940a88c88de6c5cc14852545f7d`, `43832ea7`, ideal |
| `ibmpc.pc1640-bios-8738-odd` | Amstrad PC1640 BIOS of week 38 of 1987, odd addresses (40043) | optional | no | `40043 8738.ic129`, 8192, `ac48cb892417d7998d604f3b79756140c554f476`, `768498f9`, ideal |
| `ibmpc.pc1640-iga-bios` | Amstrad PC1640 Internal Graphics Adapter BIOS (40100) | optional | no | `40100.ic913`, 32768, `98302006ee38a17c09bd75504cc18c0649174e33`, `d2d1f1ae`, ideal |
| `ibmpc.m24-bios-even` | Olivetti M24 BIOS 1.43, even addresses | optional | no | `olivetti_m24_version_1.43_low.bin`, 8192, `13423011a9bae3f3193e8c199f98a496cab48c0f`, `ff7e0f10`, ideal |
| `ibmpc.m24-bios-odd` | Olivetti M24 BIOS 1.43, odd addresses | optional | no | `olivetti_m24_version_1.43_high.bin`, 8192, `1066dcc849e6289b5ac6372c84a590e456d497a6`, `04e697ba`, ideal |
| `ibmpc.6300-bios-even` | AT&T PC 6300 BIOS 1.1, even addresses | optional | no | `AT&T PC 6300 - BIOS ROM - Version 1.1 - Low.bin`, 8192, `51259cf9fd9f6a6855d52730206ff66ad3367ea4`, `ec494e66`, ideal |
| `ibmpc.6300-bios-odd` | AT&T PC 6300 BIOS 1.1, odd addresses | optional | no | `AT&T PC 6300 - BIOS ROM - Version 1.1 - High.bin`, 8192, `c2ede7ce4472c77462d1d841e2b47e8b306c563d`, `f08e859a`, ideal |
| `ibmpc.m24-characters` | Olivetti M24 character generator (GO380 258) | optional | no | `m24 graphics board go380 258 pqbq.bin`, 4096, `ea34ee527c5632d049ec11a7ae0fde9e6dee545f`, `04495786`, ideal |
| `ibmpc.m24-display-prom` | Olivetti M24 display timing PROM (GI 9433-0088) | optional | no | `m24 graphics board go380 gi 9433-0088.bin`, 4096, `634c2d165d401883a955e144a0abfa2078a47013`, `5725e660`, ideal |
| `ibmpc.m24-keyboard-controller` | Olivetti M24 keyboard controller (TMS7000) | optional | no | `pdbd.tms2516.kbdmcu_replacement_board.10u`, 2048, `25b4c24e19ff91924c53557c66513ab242d926c6`, `b8c4c18a`, ideal |
| `ibmpc.m24-keyboard` | Olivetti M24 keyboard (8049) | optional | no | `m24_8049_int.bin`, 2048, `b5076d40c255e17dc93478e2254ea19aff4918b3`, `ef26ca15`, ideal |
| `ibmpc.5170-bios-1985-even` | AT BIOS of 10 June 1985, even addresses (6480090) | optional | no | `6480090.u27`, 32768, `18022e93a0412c8477e58f8c61a87718a0b9ab0e`, `99703aa9`, ideal |
| `ibmpc.5170-bios-1985-odd` | AT BIOS of 10 June 1985, odd addresses (6480091) | optional | no | `6480091.u47`, 32768, `bfa15d2180a1902cb6d38c6eed3740f5617afd16`, `013ef44b`, ideal |
| `ibmpc.5170-bios-1984-even` | AT BIOS of 10 January 1984, even addresses (6181028) | optional | no | `6181028.u27`, 32768, `3e52cfa6a6a62b4e8576f4fe076c858c220e6c1a`, `f6573f2a`, ideal |
| `ibmpc.5170-bios-1984-odd` | AT BIOS of 10 January 1984, odd addresses (6181029) | optional | no | `6181029.u47`, 32768, `a7b885cfd38710c9bc509da1e3ba9b543a2760be`, `7075fbb2`, ideal |
| `ibmpc.5170-bios-1985-11-even` | AT BIOS of 15 November 1985, even addresses (61X9266) | optional | no | `BIOS_5170_15NOV85_U27_61X9266_27256.BIN`, 32768, `8e8e5c863ae3b8c55fd394e345d8cca48b6e575c`, `4995be7a`, ideal |
| `ibmpc.5170-bios-1985-11-odd` | AT BIOS of 15 November 1985, odd addresses (61X9265) | optional | no | `BIOS_5170_15NOV85_U47_61X9265_27256.BIN`, 32768, `22ed4e2be9f948682891e2fd056a97dbea01203c`, `c32713e4`, ideal |
| `ibmpc.5170-landmark-even` | Supersoft/Landmark diagnostics 1.2 for the AT, even addresses | optional | no | `5170_EVEN_LOW_U27_27256.bin`, 32768, `c4a5310341f346dd072d096152060ef5e4430a7f`, `6790392d`, ideal |
| `ibmpc.5170-landmark-odd` | Supersoft/Landmark diagnostics 1.2 for the AT, odd addresses | optional | no | `5170_ODD_HIGH_U47_27256.bin`, 32768, `97a0cf589b93551ed1d03bd622cbc8fd5634512f`, `4c0f3db4`, ideal |
| `ibmpc.es1840-4-0` | ES-1840 BIOS, version 4, ROM 1 | optional | no | `000-04-971b.bin`, 2048, `9f954e4c48156d573a8e0109e7ca652be9e6036a`, `06aeaee8`, ideal |
| `ibmpc.es1840-4-1` | ES-1840 BIOS, version 4, ROM 2 | optional | no | `002-04-9e17.bin`, 2048, `02ea1b3ae9662f5c64c58920a32ca9db0f6fbd12`, `d59712df`, ideal |
| `ibmpc.es1840-4-2` | ES-1840 BIOS, version 4, ROM 3 | optional | no | `001-04-92b7.bin`, 2048, `c98b777fdeceadd72d6eb9465b3501b9ead55a08`, `3fae650a`, ideal |
| `ibmpc.es1840-4-3` | ES-1840 BIOS, version 4, ROM 4 | optional | no | `003-04-3ccb.bin`, 2048, `538e13639ad2b4c30bd72582e323181e63513306`, `7fc362c7`, ideal |
| `ibmpc.es1840-1-0` | ES-1840 BIOS, version 1, ROM 1 | optional | no | `000-01.bin`, 2048, `8168bdee30698f4f9aa7bbb6dfabe62dd723cec5`, `c3ab1fad`, ideal |
| `ibmpc.es1840-1-1` | ES-1840 BIOS, version 1, ROM 2 | optional | no | `002-01.bin`, 2048, `f9b1da60c848e68ff1c154d695a36a0833de4804`, `ce4dddb7`, ideal |
| `ibmpc.es1840-1-2` | ES-1840 BIOS, version 1, ROM 3 | optional | no | `001-01.bin`, 2048, `9684d33b92743749704587a48e679ef7a3b20f9c`, `601d1155`, ideal |
| `ibmpc.es1840-1-3` | ES-1840 BIOS, version 1, ROM 4 | optional | no | `003-01.bin`, 2048, `ce7fffa41897405ee64fd4e86015e774f8bd108a`, `14b40431`, ideal |
| `ibmpc.es1841-2-0` | ES-1841 BIOS, version 2, ROM 1 | optional | no | `012-02-37f6.bin`, 2048, `874b62f9cee8d3b974f33732f94eff10fc002c44`, `8f5c6a20`, ideal |
| `ibmpc.es1841-2-1` | ES-1841 BIOS, version 2, ROM 2 | optional | no | `013-02-2552.bin`, 2048, `d6ed743ebe9c130925c9f17aad1a45db9194c967`, `e3c10128`, ideal |
| `ibmpc.es1841-2-2` | ES-1841 BIOS, version 2, ROM 3 | optional | no | `014-02-0fbe.bin`, 2048, `8034cd6ff5778365dc9daa494524f1753a74f1ed`, `f8517e5e`, ideal |
| `ibmpc.es1841-2-3` | ES-1841 BIOS, version 2, ROM 4 | optional | no | `015-02-d736.bin`, 2048, `ee981ce90870b6546a18f2a2e64d71b0038ce0dd`, `8538c52a`, ideal |
| `ibmpc.es1841-2-4` | ES-1841 BIOS, version 2, ROM 5 | optional | no | `016-02-5b2c.bin`, 2048, `c527e29796537787c0f6c329f3c203f6131ca77f`, `3d1d1e67`, ideal |
| `ibmpc.es1841-2-5` | ES-1841 BIOS, version 2, ROM 6 | optional | no | `017-02-4b9d.bin`, 2048, `5ddcb9c13564be208c5068c105444a87159c67ee`, `1b985264`, ideal |
| `ibmpc.es1841-2-6` | ES-1841 BIOS, version 2, ROM 7 | optional | no | `018-02-7090.bin`, 2048, `6356426820c5326a7893a437d54b02f250ef8609`, `75ca7d7e`, ideal |
| `ibmpc.es1841-2-7` | ES-1841 BIOS, version 2, ROM 8 | optional | no | `019-02-0493.bin`, 2048, `7b3aa24a63ee31b194297eb1e61c3827edfcb95a`, `61aae23d`, ideal |
| `ibmpc.es1841-1-0` | ES-1841 BIOS, version 1, ROM 1 | optional | no | `012-01-3107.bin`, 2048, `785f1dceb6e2b4618f5c5f0af15eb74a8c951448`, `77957396`, ideal |
| `ibmpc.es1841-1-1` | ES-1841 BIOS, version 1, ROM 2 | optional | no | `013-01-203f.bin`, 2048, `2e948f2ad262de306d889b7964c3f1aad45ff5bc`, `768bd3d5`, ideal |
| `ibmpc.es1841-1-2` | ES-1841 BIOS, version 1, ROM 3 | optional | no | `014-01-fa40.bin`, 2048, `a6339ee8af516f834826b7828a5cf79cb650480c`, `47722b58`, ideal |
| `ibmpc.es1841-1-3` | ES-1841 BIOS, version 1, ROM 4 | optional | no | `015-01-bf1d.bin`, 2048, `d0ebed586eb13031477c2e071c50416682f80489`, `b585b5ea`, ideal |
| `ibmpc.es1841-1-4` | ES-1841 BIOS, version 1, ROM 5 | optional | no | `016-01-65f7.bin`, 2048, `17fbcd60dacd1d3f8d8355db429f97e4d1d1ac88`, `28a07db4`, ideal |
| `ibmpc.es1841-1-5` | ES-1841 BIOS, version 1, ROM 6 | optional | no | `017-01-5be1.bin`, 2048, `ee889184067e2680b29a8ef1c3a76cf5afd4c78d`, `928bda26`, ideal |
| `ibmpc.es1841-1-6` | ES-1841 BIOS, version 1, ROM 7 | optional | no | `018-01-7090.bin`, 2048, `6356426820c5326a7893a437d54b02f250ef8609`, `75ca7d7e`, ideal |
| `ibmpc.es1841-1-7` | ES-1841 BIOS, version 1, ROM 8 | optional | no | `019-01-0492.bin`, 2048, `f3936d2cb4e6d130dd732973f126c3aa20612463`, `8a9d593e`, ideal |
| `ibmpc.es1841-3-0` | ES-1841 BIOS, version 3, ROM 1 | optional | no | `012-03-37e7.bin`, 2048, `119121e1b4af1c44b9b8c2edabe7dc1d3019c4a6`, `49992bd5`, ideal |
| `ibmpc.es1841-3-1` | ES-1841 BIOS, version 3, ROM 2 | optional | no | `013-03-2554.bin`, 2048, `e37514fc4cb8a5cbe68e7564e0e07d5116c4021a`, `834bd7d7`, ideal |
| `ibmpc.es1845-0` | ES-1845 BIOS, ROM 1 | optional | no | `184500.bin`, 2048, `3af53f27b49bbc731bf51f9300fbada23a1bfcfc`, `7c472ef7`, ideal |
| `ibmpc.es1845-1` | ES-1845 BIOS, ROM 2 | optional | no | `184501.bin`, 2048, `d7bb022213d09bbf2a8107fe4f1cd27b23939e18`, `db240dc6`, ideal |
| `ibmpc.es1845-2` | ES-1845 BIOS, ROM 3 | optional | no | `184502.bin`, 2048, `7f2a297588fef1bc750c57e6ae0d5acf3d27c486`, `149e7e29`, ideal |
| `ibmpc.es1845-3` | ES-1845 BIOS, ROM 4 | optional | no | `184503.bin`, 2048, `cf1fba4e67c8e1dd8cdda547118e84b704029b03`, `e28cbd74`, ideal |
| `ibmpc.es1845-4` | ES-1845 BIOS, ROM 5 | optional | no | `184504.bin`, 2048, `58f7abab08b9d2f0a1c1636e11bb72af2694c95f`, `55fa7a1d`, ideal |
| `ibmpc.es1845-5` | ES-1845 BIOS, ROM 6 | optional | no | `184505.bin`, 2048, `08117e449f0d04f96041cff8d34893f500f3760d`, `c807e3f5`, ideal |
| `ibmpc.es1845-6` | ES-1845 BIOS, ROM 7 | optional | no | `184506.bin`, 2048, `7822dd7f715ef00ccf6d8408be8bbfe01c2eba20`, `24f5c27c`, ideal |
| `ibmpc.es1845-7` | ES-1845 BIOS, ROM 8 | optional | no | `184507.bin`, 2048, `7b0fbdf1315230633e39574ac7360163bc7361e1`, `75122203`, ideal |
| `ibmpc.iskra1030-even` | Iskra 1030M BIOS, even bytes | optional | no | `iskra-1030m_0.rom`, 8192, `2fe117c9f4f8c4b59085d5a41f919d743c425fdd`, `0d698e19`, ideal |
| `ibmpc.iskra1030-odd` | Iskra 1030M BIOS, odd bytes | optional | no | `iskra-1030m_1.rom`, 8192, `b0b7ebe14324ada8aa9a6926a82b18e80f78a257`, `fe808337`, ideal |
| `ibmpc.iskra1031-1-even` | Iskra 1031 BIOS, version 1, even bytes | optional | no | `150-02.bin`, 8192, `f5f3ece67c025c0033716ff516e1a34fbeb32749`, `e33fb974`, ideal |
| `ibmpc.iskra1031-1-odd` | Iskra 1031 BIOS, version 1, odd bytes | optional | no | `150-03.bin`, 8192, `90ef48955e0df556dc06a000a797ef42ccf430c5`, `8c482258`, ideal |
| `ibmpc.iskra1031-2-even` | Iskra 1031 BIOS, version 2, even bytes | optional | no | `150-06.bin`, 8192, `08c0a0fc50a75e6207b1987bae389cca60893eac`, `1adbf969`, ideal |
| `ibmpc.iskra1031-2-odd` | Iskra 1031 BIOS, version 2, odd bytes | optional | no | `150-07.bin`, 8192, `c96f066251a7343eac8113ea9dcb2cb12d0334d5`, `0dc4b65a`, ideal |
| `ibmpc.to16-bios` | Thomson TO16 BIOS | optional | no | `to16_103.bin`, 32768, `fcc61bbfe49164c4b79c368fb782d1ecc17e0a42`, `a2d55e16`, ideal |
| `ibmpc.iskra1030-characters` | Iskra 1030M character generator | optional | no | `iskra-1030m.chr`, 8192, `5bd7cb1705a69bd16115a4c9ed1c2748a5c8ad51`, `50b162eb`, ideal |
| `ibmpc.iskra1031-characters` | Iskra 1031 character generator | optional | no | `iskra-1031_font.bin`, 8192, `ad7e81a0c9abc224671422bbcf6f6262da92b510`, `f4d62e80`, ideal |
| `ibmpc.at286-bios` | AMI 286 BIOS of 9 April 1990 (D286-6061) | optional | no | `ami_d286-6061-040990-k0.bin`, 65536, `9d95da3b40c5f13d096823f383aba099b3a77183`, `1679c1b5`, ideal |
| `ibmpc.at386-bios` | AMI 386 BIOS of 6 June 1992 | optional | no | `ami386.bin`, 65536, `8289ba36a3dfc3324333b1a834bc6b0402b546f0`, `3a807d7f`, ideal |
| `ibmpc.at486-bios` | AMI 486 BIOS of 7 July 1991 | optional | no | `at486.bin`, 65536, `51b41fa44d92151025fc9ad06e518e906935e689`, `31214616`, ideal |
| `ibmpc.at486-award-bios` | Award 486 BIOS 4.50G of 2 November 1994, which has a PS/2 mouse | optional | no | `3073.bin`, 65536, `ee93a2f1ec84a3d67e267d0a490029f9165f1533`, `a6723863`, ideal |
| `ibmpc.ega-bios` | Enhanced Graphics Adapter BIOS (6277356) | optional | no | `6277356.u44`, 16384, `dc0794499b3e499c5777b3aa39554bbf0f2cc19b`, `dc146448`, ideal |
| `ibmpc.vga-bios` | PS/2 Display Adapter BIOS, a VGA for the AT (90X8941) | optional | no | `ibm-vga.bin`, 32768, `dce6491424f1726203776dfae9a967a98a4ba7b5`, `74e3fadb`, ideal |
| `ibmpc.et4000-bios` | Tseng ET4000AX BIOS | optional | no | `et4000.bin`, 32768, `945d405b0fb4b8f26830d495881f8587d90e5ef9`, `f1e817a8`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## Elektronika BK (`bk`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `bk.monitor` | BK-0010 monitor | **required** | no | `BK-0010 monitor`, 8192, `4e83a94ae5155bbea14d7331a5a8db82457bd5ae`, `26c6e8a0`, ideal |
| `bk.basic1` | BK-0010-01 BASIC, ROM 1 | **required** | no | `BK-0010-01 BASIC, ROM 1`, 8192, `5ea4db1eaac87bd0ac96e52a608bc783709f5042`, `5e3ff5da`, ideal |
| `bk.basic2` | BK-0010-01 BASIC, ROM 2 | **required** | no | `BK-0010-01 BASIC, ROM 2`, 8192, `acf068925e4052989b05dd5cf736a1dab5438011`, `ea63863c`, ideal |
| `bk.basic3` | BK-0010-01 BASIC, ROM 3 | **required** | no | `BK-0010-01 BASIC, ROM 3`, 8064, `b5463f08e7c5f9f5aa31a2e7b6c1ed94fe029d65`, `63f3df2e`, ideal |
| `bk.focal` | BK-0010 FOCAL | optional | no | `BK-0010 FOCAL`, 8192, `75df26f81ebd281bcb5c55ba81a7d97f31e388b2`, `717149b7`, ideal |
| `bk.tests` | BK-0010 tests | optional | no | `BK-0010 tests`, 8064, `6b14d552045194a3004bb6b795a2538110921519`, `91aecb4d`, ideal |
| `bk.disk327` | BK disk controller, 327 | optional | no | `BK disk controller, 327`, 4096, `28eefbb63047b26e4aec104aeeca74e2f9d0276c`, `ed8a43ae`, ideal |
| `bk.disk326` | BK disk controller, 326 | optional | no | `BK disk controller, 326`, 4096, `14f29dcb0fa81f7f1a8efade0bda66b042e47aba`, `fde7583d`, ideal |
| `bk.smk512` | SMK-512 BIOS 2.05 | optional | no | `SMK-512 BIOS 2.05`, 4096, `4796f373e343460b2c9acf769fd4ddfa46e6e90f`, `6ca562a7`, ideal |
| `bk.bos` | BK-0011M system ROM | optional | no | `BK-0011M system ROM`, 8192, `7e9a30e38d7b78981999821640a68a201bb6df01`, `8ffd5efa`, ideal |
| `bk.basic11m0` | BK-0011M BASIC, ROM 1 | optional | no | `BK-0011M BASIC, ROM 1`, 16384, `9d76f3eefd64e032c763fa1ebf9cd3d9bd22317a`, `e71f9339`, ideal |
| `bk.basic11m1` | BK-0011M BASIC, ROM 2 | optional | no | `BK-0011M BASIC, ROM 2`, 8192, `34fa37599f2f9eb607390ef2458a3c22d87f09a9`, `4c68ff59`, ideal |
| `bk.bosext` | BK-0011M system ROM's extension | optional | no | `BK-0011M system ROM's extension`, 8192, `f087af69044432a1ef2431a72ac06946e32f2dd3`, `b2e4c33c`, ideal |

## Grundy NewBrain (`newbrain`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `newbrain.characters` | NewBrain character ROM | **required** | no | `NewBrain character ROM`, 4096, `29f3e672fc41792ac2f2b405e571d79235193561`, `6a38b7a2`, ideal |
| `newbrain.cop420` | NewBrain COP420 controller | **required** | no | `NewBrain COP420 controller`, 1024, `5822e16aa794545600bf7a9dbee2ef467ca2a3e0`, `a1388ee7`, ideal |
| `newbrain.ab191` | NewBrain ROM AB 1.91 | **required** | no | `NewBrain ROM AB 1.91`, 8192, `cce8d0ae7aa40245907ea38b7956c62d039d45b7`, `b7be8d89`, ideal |
| `newbrain.cd1` | NewBrain ROM CD, issue 1 | **required** | no | `NewBrain ROM CD, issue 1`, 8192, `ef688be4e75aced61f487c928258c8932a0ae00a`, `6b4d9429`, ideal |
| `newbrain.ef1` | NewBrain ROM EF, issue 1 | **required** | no | `NewBrain ROM EF, issue 1`, 8192, `74b517ca223cefb588e9f49e72ff2d4f1627efc6`, `20dd0b49`, ideal |
| `newbrain.ab19` | NewBrain ROM AB 1.9 | optional | no | `NewBrain ROM AB 1.9`, 8192, `351d248e69a77fa552c2584049006911fb381ff0`, `d0283eb1`, ideal |
| `newbrain.ab1` | NewBrain ROM AB, issue 1 | optional | no | `NewBrain ROM AB, issue 1`, 8192, `a6fd9945a3dca47636887da2125fde3f9b1d4e25`, `308f1f72`, ideal |
| `newbrain.abs2` | NewBrain ROM AB, series 2 | optional | no | `NewBrain ROM AB, series 2`, 8192, `80d83a2ea3089504aa68b6cf978d80d296cd9bda`, `9a042acb`, ideal |
| `newbrain.efs2` | NewBrain ROM EF, series 2 | optional | no | `NewBrain ROM EF, series 2`, 8192, `c0c816b4d4135b762f2c5f1b24209d0096f22e56`, `b222d798`, ideal |
| `newbrain.ab20` | NewBrain ROM AB 2.0 | optional | no | `NewBrain ROM AB 2.0`, 8192, `753b4530a518ad832e4b81c4e5430355ba3f62e0`, `3d76d0c8`, ideal |
| `newbrain.cdef20` | NewBrain ROM CDEF 2.0 | optional | no | `NewBrain ROM CDEF 2.0`, 16384, `1ada7fbf207809537ec1ffb69808524300622ada`, `f65b2350`, ideal |
| `newbrain.e415` | NewBrain expansion ROM E415, issue 3 | optional | no | `NewBrain expansion ROM E415, issue 3`, 8192, `04e03f230f4b368027442a7c2084dae877f53713`, `2f88bae5`, ideal |
| `newbrain.e416` | NewBrain expansion ROM E416, issue 3 | optional | no | `NewBrain expansion ROM E416, issue 3`, 8192, `19b0cfce4c8b220eb1648b467f94113bafcb14e0`, `8b5099d8`, ideal |
| `newbrain.e417` | NewBrain expansion ROM E417, issue 2 | optional | no | `NewBrain expansion ROM E417, issue 2`, 8192, `f90db4f8318777313a862b3d5bab83c2fd260010`, `6a7afa20`, ideal |
| `newbrain.d413` | NewBrain CP/M ROM D413, issue 2 | optional | no | `NewBrain CP/M ROM D413, issue 2`, 8192, `9b994db05e79b70e283bb379972778ce39b3c2e1`, `29cab1e7`, ideal |
| `newbrain.d417` | NewBrain disk controller ROM D417, issue 2 | optional | no | `NewBrain disk controller ROM D417, issue 2`, 8192, `c85a76a5ff7054f4ef4a472ce99ebaed1abd269c`, `e8bda8b9`, ideal |

## Korvet (`korvet`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `korvet.v20` | Korvet: ROM 2.0 | **required** | no | `Korvet: ROM 2.0`, 24576, `dba67e63457251814ad5c0fe6bb6d584eea5c7d2`, `d6c36a45`, ideal |
| `korvet.font` | Korvet: character ROM | **required** | no | `Korvet: character ROM`, 8192, `58f1d6e393253b1e8b497ce0880b6eff6d85b42a`, `fb1cd3d4`, ideal |
| `korvet.v11` | Korvet: ROM 1.1 | optional | no | `Korvet: ROM 1.1`, 24576, `c3484c3f1f3d252475979283c073286b8661d2b9`, `81bdc2af`, ideal |
| `korvet.cpm` | Korvet: CP/M in ROM | optional | no | `Korvet: CP/M in ROM`, 16384, `fec6623291a38990b003e818683cd5edfb494c36`, `7a38d7f6`, ideal |
| `korvet.neiva1` | Korvet: Neiva, ROM 1 | optional | no | `Korvet: Neiva, ROM 1`, 8192, `68f390e846e1290df68419d522088d5325682945`, `9cc28f67`, ideal |
| `korvet.neiva2` | Korvet: Neiva, ROM 2 | optional | no | `Korvet: Neiva, ROM 2`, 8192, `607f2a2d8b1de469125c6c02b9ffc65649b753a2`, `31b53dc4`, ideal |
| `korvet.neiva3` | Korvet: Neiva, ROM 3 | optional | no | `Korvet: Neiva, ROM 3`, 8192, `1ec2fa9983be5579abff7247fc9b98fe50661bd9`, `d05c80df`, ideal |
| `korvet.bk8t1` | Korvet: BK-8T, ROM 1 | optional | no | `Korvet: BK-8T, ROM 1`, 8192, `e3a10c9ce3f333928eb0d5f9b84e159e41fae6ca`, `f1e16ddc`, ideal |
| `korvet.bk8t2` | Korvet: BK-8T, ROM 2 | optional | no | `Korvet: BK-8T, ROM 2`, 8192, `08f79785846369d410a4183f0d60b856d6d70199`, `d4431d97`, ideal |
| `korvet.bk8t3` | Korvet: BK-8T, ROM 3 | optional | no | `Korvet: BK-8T, ROM 3`, 8192, `caaa638afe80eb83fc30b07dd6d1e40b66ddc6d1`, `74781903`, ideal |
| `korvet.bk8t_font` | Korvet: BK-8T, character ROM | optional | no | `Korvet: BK-8T, character ROM`, 8192, `c334e50fd31b1f42c7668b89772487971a6875cb`, `d164bada`, ideal |
| `korvet.kontur1` | Korvet: Kontur, version 1 | optional | no | `Korvet: Kontur, version 1`, 8192, `9a0f9079256cefc6169ae4ba2114841d1f380480`, `92cd441e`, ideal |
| `korvet.kontur_font` | Korvet: Kontur, version 1, character ROM | optional | no | `Korvet: Kontur, version 1, character ROM`, 8192, `6d5fcb214805c5fc44ef98a97219158ff7826ac0`, `14d33790`, ideal |
| `korvet.kontur2` | Korvet: Kontur, version 2 | optional | no | `Korvet: Kontur, version 2`, 8192, `22022a3c6882dbc5ea28d7815f00c182bbaef9e1`, `5256d101`, ideal |

## Agat (`agat`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `agat.monitor7` | Agat-7: monitor ROM | **required** | no | `Agat-7: monitor ROM`, 2048, `6089d46b7addc4e2ae096b2cf81124681bd2b27a`, `071fda0b`, ideal |
| `agat.font7` | Agat-7: character ROM | **required** | no | `Agat-7: character ROM`, 2048, `0bda26ae7ad75f74da835c0cf6d9928f9508844c`, `fcffb490`, ideal |
| `agat.boot140_7` | Agat-7: 140K disk controller | **required** | no | `Agat-7: 140K disk controller`, 256, `71626d3d2d4bbeeac2b77585b45a5566d20b8d34`, `c6e4850c`, ideal |
| `agat.boot840` | Agat: 840K disk controller | **required** | no | `Agat: 840K disk controller`, 256, `5d369bad6cdd6a70b0bb16480eba69640de87a2e`, `94266928`, ideal |
| `agat.monitor9` | Agat-9: monitor ROM | **required** | no | `Agat-9: monitor ROM`, 2048, `02217f0785913b41fc25eabcff70fa814799c69a`, `b90bb66a`, ideal |
| `agat.font9` | Agat-9: character ROM | **required** | no | `Agat-9: character ROM`, 2048, `5a5a202000576b88b4ae2e180dd2d1b9b337b594`, `8c55c984`, ideal |
| `agat.boot140_9` | Agat-9: 140K disk controller | **required** | no | `Agat-9: 140K disk controller`, 256, `bf955189ebffe874c20ef649a3db8177dc16af61`, `964a0ce2`, ideal |
| `agat.monitor91` | Agat-9: monitor ROM, the other version | optional | no | `Agat-9: monitor ROM, the other version`, 2048, `7fe1ede32b5525255f82597ca9c3c2034c5996fa`, `89b10fc1`, ideal |

## UKNC (`uknc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `uknc.rom` | UKNC ROM | **required** | no | `UKNC ROM, 32K`, 32768, `b3c7c678c41ffa9b37f654fbf20fef7d19e6407b`, `a1536994`, ideal<br>`UKNC ROM, without the last 512 bytes`, 32256, `3009c138715059216db4cc284134713de89c0158`, `48d3da77`, ideal |

## Vector-06C (`vector06`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vector06.unboot32k` | Vector-06C: Universal boot, 32K, with BASIC and the Monitor | **required** | no | `Vector-06C: Universal boot, 32K, with BASIC and the Monitor`, 32768, `8cd7fb658896a7066ae93b10eaafa0f12139ad81`, `28c9b5cd`, ideal |
| `vector06.unboot2k` | Vector-06C: Universal boot, 2K | optional | no | `Vector-06C: Universal boot, 2K`, 2048, `7e5e3acfdbea2e52b0d64c5868821deaec383815`, `4c80dc31`, ideal |
| `vector06.coman` | Vector-06C: Coman's boot, 2K | optional | no | `Vector-06C: Coman's boot, 2K`, 2048, `47fa8b02f09a1d06aa63a2b90b2597b1d93d976f`, `f8c4a85a`, ideal |
| `vector06.bootbyte` | Vector-06C: Byte's boot, 2K | optional | no | `Vector-06C: Byte's boot, 2K`, 2048, `a112f4fe519bc3dbee85b09040d4804a17c9eda2`, `3b42fd9d`, ideal |
| `vector06.bootos` | Vector-06C: OS boot, 512 bytes | optional | no | `Vector-06C: OS boot, 512 bytes`, 512, `6732f4a360cd38112c53c458842d31f5b035cf59`, `46bef038`, ideal |
| `vector06.boot512` | Vector-06C: The first machines' tape loader, 512 bytes | optional | no | `Vector-06C: The first machines' tape loader, 512 bytes`, 512, `f6fe15cb0974aed30f9b7aa72133324a66d1ed3f`, `a0b1c6b2`, ideal |

## Tesla PMD 85 (`pmd85`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pmd85.pmd85-2a` | PMD 85-2A monitor | **required** | no | `PMD 85-2A monitor`, 4096, `7363341596367d08b9a98767c6585ce18dfd03af`, `5a9a961b`, ideal<br>`PMD 85-2A monitor, another dump`, 4096, `d0fd481ae4a9475c50408bb8a190c423984f56b0`, `87a37680`, acceptable |
| `pmd85.basic2a` | PMD 85-2A BASIC-G module | **required** | no | `PMD 85-2A BASIC-G module`, 9216, `edcaf2420cac9771596ead5c86c41116b228eca3`, `6ff379ad`, ideal |
| `pmd85.pmd85-1` | PMD 85-1 monitor | optional | no | `PMD 85-1 monitor`, 4096, `afa3ec0d03228adc5287a4cba905ce7ad0497dff`, `ef50b416`, ideal |
| `pmd85.basic1` | PMD 85-1 BASIC-G module | optional | no | `PMD 85-1 BASIC-G module`, 9216, `3bd0f92f37a3f2ee539916dc75508bda37433a72`, `4fc37d45`, ideal |
| `pmd85.pmd85-2` | PMD 85-2 monitor | optional | no | `PMD 85-2 monitor`, 4096, `6facdf37bb012714244b012a0c4bd715a956e42b`, `d4786f63`, ideal |
| `pmd85.basic2` | PMD 85-2 BASIC-G module | optional | no | `PMD 85-2 BASIC-G module`, 9216, `3bfc0e9a5cd5187da573b5d539d7246358125a88`, `fc4a3ebf`, ideal |
| `pmd85.pmd85-3` | PMD 85-3 monitor | optional | no | `PMD 85-3 monitor`, 8192, `5f131e27ae3ec8907adbe5cd228c67d131066084`, `83e22c47`, ideal |
| `pmd85.basic3` | PMD 85-3 BASIC-G module | optional | no | `PMD 85-3 BASIC-G module`, 10240, `d086040abf4c0a7e5da8cf4db7d1668a1d9309a4`, `1e30e91d`, ideal |
| `pmd85.alfa` | Didaktik Alfa monitor | optional | no | `Didaktik Alfa monitor`, 4096, `db93b5de1e16b5ae71be08feb083a2ac15759495`, `e425eedb`, ideal |
| `pmd85.alfa_basic` | Didaktik Alfa BASIC | optional | no | `Didaktik Alfa BASIC`, 9216, `74314d989846f64e715f64deb84cb177fa62f4a9`, `9a73bfd2`, ideal |
| `pmd85.alfa2` | Didaktik Alfa 2 ROM | optional | no | `Didaktik Alfa 2 ROM`, 16384, `fe4b5d22da4a33adcd110b3b78eeb89573933df0`, `4282ec39`, ideal |
| `pmd85.mato` | MAŤO ROM: Monitor and BASIC | optional | no | `MAŤO ROM: Monitor and BASIC`, 16384, `4ff2cd4b07a1a700c55f92e5b381c04f758fb461`, `574110a6`, ideal |
| `pmd85.mato_ru` | MAŤO ROM: Monitor and BASIC, Russian | optional | no | `MAŤO ROM: Monitor and BASIC, Russian`, 16384, `0d9ea9a9380e2af011a2f0b64c534dd0eb0a1fac`, `44b68be4`, ideal |
| `pmd85.mato_lan` | MAŤO ROM: Monitor and BASIC with a network | optional | no | `MAŤO ROM: Monitor and BASIC with a network`, 16384, `2a3dacf8e3e7637109c9d267f589a00881e9a5f4`, `422cddde`, ideal |
| `pmd85.mato_games` | MAŤO ROM: Games | optional | no | `MAŤO ROM: Games`, 16384, `38ce0b6a26d48a09fdf96863c3eaf3705aca2590`, `ca25880d`, ideal |
| `pmd85.mato_games2_en` | MAŤO ROM: Games, second set, English | optional | no | `MAŤO ROM: Games, second set, English`, 16384, `6cc73a6b58921b33691d2751dee28428456eb222`, `47e039c8`, ideal |
| `pmd85.mato_games2_sk` | MAŤO ROM: Games, second set, Slovak | optional | no | `MAŤO ROM: Games, second set, Slovak`, 16384, `9e7289d971a957bf161c317e5fa76db3289ee23c`, `d0c9b1e7`, ideal |
| `pmd85.mato_games3` | MAŤO ROM: Games, third set | optional | no | `MAŤO ROM: Games, third set`, 16384, `b3e45c56d2800c69a0bb02febda6fa715f1afbc3`, `9352f2c1`, ideal |

## Toshiba Pasopia (`pasopia`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pasopia.bios7` | Pasopia 7 BIOS | **required** | no | `Pasopia 7 BIOS`, 16384, `ac93ae62db4c67de815f45de98c79cfa1313857d`, `b8111407`, ideal |
| `pasopia.basic7` | Pasopia 7 T-BASIC7 | **required** | no | `Pasopia 7 T-BASIC7`, 32768, `5e1a91dfb293bca5cf145b0a0c63217f04003ed1`, `8a58fab6`, ideal |
| `pasopia.font7` | Pasopia 7 character ROM | **required** | no | `Pasopia 7 character ROM`, 4096, `1ff5c2c35f07d7481c4c22a453192d9458590eb0`, `aabf66e8`, ideal |
| `pasopia.tbasic` | Pasopia T-BASIC | optional | no | `Pasopia T-BASIC`, 32768, `bbec45a3bad8d184505cc6fe1f6e2e60a7fb53f2`, `f53774ff`, ideal |
| `pasopia.font` | Pasopia character ROM | optional | no | `Pasopia character ROM`, 2048, `d25327dfaa40b0f4144698e3bad43125fd8e46d0`, `b5693720`, ideal |
| `pasopia.kanji` | Kanji ROM PAC (PA7246) | optional | no | `Kanji ROM PAC (PA7246)`, 131072, `5c21cf1f241ef1fa0b41009ea41e81771729785f`, `6109e308`, ideal<br>`Kanji ROM PAC, TOSEC's dump`, 131072, `f5d849a55abf64a360a6277f47ebfe3f16d257ad`, `219eaee5`, acceptable |

## Robotron Z 9001, KC 85/1 and KC 87 (`kc87`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `kc87.os11` | KC 87: OS 1.1 | optional | no | `OS 1.1`, 4096, `181403b4b374828e6a087dc88b68f08d4552fb61`, `72e6542e`, ideal |
| `kc87.os12` | KC 87: OS 1.2 | optional | no | `OS 1.2`, 4096, `553609631f5eaa7d6758a73f56c613e280a5b310`, `9fe60a92`, ideal |
| `kc87.os13` | KC 87: OS 1.3 | optional | no | `OS 1.3`, 4096, `b1df6b499517c8366a0795030ee800e8a258e938`, `a357d093`, ideal |
| `kc87.basic85` | KC 87: BASIC (KC 87.10) | optional | no | `BASIC (KC 87.10)`, 10240, `ea85b53e21429c4cb85cdb81b92f278a8f4eb574`, `c508d45e`, ideal |
| `kc87.basic86` | KC 87: Plotter-BASIC (KC 87.20) | optional | no | `Plotter-BASIC (KC 87.20)`, 10240, `8ffecc64ba35c953c93738f8568c83dc6af1ae72`, `9e8f6380`, ideal |
| `kc87.font` | Z 9001 and KC 85/1 character ROM | optional | no | `Z 9001 character ROM`, 2048, `2e4928ba7161f5cce7173b7d2ded3d6596ae2aa2`, `dd9c0f4e`, ideal |
| `kc87.font87` | KC 87 character ROM | optional | no | `KC 87 character ROM`, 2048, `b378d321a62f43234ed1667a37169035edd64365`, `8984fff3`, ideal |
| `kc87.font_umlaut` | Z 9001 character ROM with a second, German set | optional | no | `Z 9001 character ROM, two sets`, 4096, `6f834e70966580e30ef7e315db1ab30d6dc3bd51`, `6e562f44`, ideal |
| `kc87.boot` | KC 87 boot module (for the floppy module) | optional | no | `KC 87 boot module`, 1280, `19278338b99c45bd0545bf6cb484a1d9b06f2dba`, `701c9b91`, ideal |

## Cambridge Z88 (`z88`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `z88.oz400` | Z88: OZ 4.0, British | optional | no | `OZ 4.0, British`, 131072, `23c63ceced72d0a9031cba08d2ebc72ca336921d`, `1356d440`, ideal |
| `z88.oz300` | Z88: OZ 3.0, British | optional | no | `OZ 3.0, British`, 131072, `ceb688025b79454cf229cae4dbd0449df2747f79`, `802cb9aa`, ideal |
| `z88.oz220` | Z88: OZ 2.2, British | optional | no | `OZ 2.2, British`, 131072, `5d89e8d98d2cc0acb8cd42dbfca601b7bd09c51e`, `0ae7d0fc`, ideal |
| `z88.oz321dk` | Z88: OZ 3.21, Danish | optional | no | `OZ 3.21, Danish`, 131072, `7b0d44af2688d0fe47667e0424860aafa0948dae`, `baa80408`, ideal |
| `z88.oz401fi` | Z88: OZ 4.01, Finnish | optional | no | `OZ 4.01, Finnish`, 131072, `bf8d3e083f1959e5a0d7e9c8d2ad0c14abd46381`, `ecd7f3f6`, ideal |
| `z88.oz326fr` | Z88: OZ 3.26, French | optional | no | `OZ 3.26, French`, 131072, `6e4c590f40f5b14d66e6559807f538fb5fa91474`, `218fbb72`, ideal |
| `z88.oz318de` | Z88: OZ 3.18, German | optional | no | `OZ 3.18, German`, 131072, `5acbfa324e2a6582ffd1af5f2e28086318d2ed27`, `d7eaf937`, ideal |
| `z88.oz323it` | Z88: OZ 3.23, Italian | optional | no | `OZ 3.23, Italian`, 131072, `29bda04ae803f2dff6357d81b3894db669d12dbf`, `13f54308`, ideal |
| `z88.oz260no` | Z88: OZ 2.60, Norwegian | optional | no | `OZ 2.60, Norwegian`, 131072, `b68b8f5bb1f69fe7a24897933b1464dc79e96d80`, `293f35c8`, ideal |
| `z88.oz319es` | Z88: OZ 3.19, Spanish | optional | no | `OZ 3.19, Spanish`, 131072, `a99a7581f47a032e1ec3b4f534c06f00f67647df`, `7a08af73`, ideal |
| `z88.oz250se` | Z88: OZ 2.50, Swedish | optional | no | `OZ 2.50, Swedish`, 131072, `3825eee346b692b16215a500250cc0c76d2d8f0b`, `dad01338`, ideal |
| `z88.oz313ch` | Z88: OZ 3.13, Swiss | optional | no | `OZ 3.13, Swiss`, 131072, `c2276a12d457f01a8fd2e2ac238aff2b5c3559d8`, `a56d732c`, ideal |
| `z88.oz317tr` | Z88: OZ 3.17, Turkish | optional | no | `OZ 3.17, Turkish`, 131072, `8d76e94f43846c736bf257d15d531c2df1e20fae`, `9468d677`, ideal |

## Amstrad NC100, NC150 and NC200 (`nc100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `nc100.v106` | The ROM of the NC100, 1.06, British | optional | no | `NC100, 1.06, British`, 262144, `ff030dd334ca867d620ee4a94b142ef0d93b69b6`, `849884f9`, ideal |
| `nc100.v100` | The ROM of the NC100, 1.00, British | optional | no | `NC100, 1.00, British`, 262144, `ce217d5a298b959ccc3d7bc5c93b1dba043f1339`, `a699eca3`, ideal |
| `nc100.de` | The ROM of the NC100, German | optional | no | `NC100, German`, 262144, `2efb26911832bf1456d76d2508e24c0733dc216d`, `bd9ce223`, ideal |
| `nc100.dk` | The ROM of the NC100, Danish | optional | no | `NC100, Danish`, 262144, `30321011384c5e10204b9a837430c36fc63580d2`, `ebb54923`, ideal |
| `nc100.sv` | The ROM of the NC100, Swedish | optional | no | `NC100, Swedish`, 262144, `1ca716c46400e2acfc4665c8e12acc3762f1e401`, `86e24cca`, ideal |
| `nc100.nc150fr` | The ROM of the NC150, French | optional | no | `NC150, French`, 524288, `f141d409dc72dc1e6662c21a147231c4df3be6b8`, `be442d14`, ideal |
| `nc100.nc150it` | The ROM of the NC150, Italian | optional | no | `NC150, Italian`, 524288, `67eb6bce0b0d4668401d9c8f5a900dc6bd135c21`, `1b2fe2fd`, ideal |
| `nc100.nc200v202` | The ROM of the NC200, 2.02 | optional | no | `NC200, 2.02`, 524288, `d849fb808a84b6f73a7d5d2676d35c3629809764`, `0919efba`, ideal |
| `nc100.nc200v201` | The ROM of the NC200, 2.01 | optional | no | `NC200, 2.01`, 524288, `fb5c93b0a3e199202c6a12548d2617f7a09bae47`, `bb8180e7`, ideal |

## Epson PX-8 (Geneva) (`px8`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `px8.rom` | The ROM of the PX-8, 28 May 1984 | optional | no | `PX-8, 28 May 1984`, 32768, `5c4545fcf1af9931b4699436294d9b6298052a7b`, `44308bdf`, ideal |
| `px8.rom830913` | The ROM of the PX-8, 13 September 1983 | optional | no | `PX-8, 13 September 1983`, 32768, `5bd48abd2a563a1ae31ff137280f40c8f756e969`, `bd3e4938`, ideal |
| `px8.font` | The PX-8's characters, from its second processor | optional | no | `PX-8 characters`, 2048, `38197edf301bb2843bea040536af545f76b3d44f`, `5b52edbd`, ideal |

## Epson PX-4 and PX-4+ (`px4`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `px4.rom` | The ROM of the PX-4 | optional | no | `PX-4`, 32768, `3d32ec79a317de7c84c378302e95f48d56505502`, `62d60dc6`, ideal |
| `px4.plus` | The ROM of the PX-4+ | optional | no | `PX-4+`, 32768, `baceee076c12f5a16f7a26000e9bc395d021c455`, `d74b9ef5`, ideal |

## Canon X-07 (`x07`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `x07.rom` | The ROM of the X-07 | **required** | no | `X-07`, 20481, `c53c22d33085ac7d5e490c5d8f41207729e5f08a`, `61a6e3cc`, ideal |
| `x07.font` | The X-07's characters, from its second processor | **required** | no | `X-07 characters`, 2048, `b0c06315a2d5c940a8f288fb6a3428d738696e69`, `b1e59a6e`, ideal |

## DVK (`dvk`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dvk.monitor` | MC1201.02 console and boot ROM (K1801RE2-279) | **required** | no | `K1801RE2-279`, 8192, `d4e54a607bac99661b58cef4e87e8036851c5452`, `100beb5b`, ideal |
| `dvk.ksm0` | KSM terminal, first ROM | **required** | no | `KSM D32`, 2048, `20f8f95119bc7fc6e0f16c67864e339a86edb44d`, `6ad62715`, ideal |
| `dvk.ksm1` | KSM terminal, second ROM | **required** | no | `KSM D33`, 2048, `1f4f82c2f88f1e8615ec02076559dc606497e654`, `5b29bcd2`, ideal |
| `dvk.ksm_font` | KSM terminal, characters | **required** | no | `KSM D31`, 2048, `c7871a96f135db05c3c8d718fbdf1728e22e72b7`, `6a8477e2`, ideal |
| `dvk.monitor_vm1` | MC1201.01 console and boot ROM (K1801RE2-000), for the DVK-1 and DVK-2 | optional | no | `K1801RE2-000`, 8192, `8603c99d99237d3dec4a022118f4ad0af358e899`, `7c8d149b`, ideal |
| `dvk.ie15` | 15IE-00-013 terminal, program, for the DVK-1 and DVK-2 | optional | no | `five chips, the later one`, 4096, `5ac4159fbb1c3b81445605e26cd97a713ae12b5f`, `14b82284`, ideal<br>`six chips, the earlier one`, 4096, `2b72dc0594e38a528400cd25aed0c47e0c432895`, `01f2e065`, ideal |
| `dvk.ie15_font` | 15IE-00-013 terminal, characters, for the DVK-1 and DVK-2 | optional | no | `15IE characters`, 2048, `6af9fb75f5375943d5c0ce9ed408e0fb4621b17e`, `ed16bf6b`, ideal |
| `dvk.basic` | BASIC in ROM (013), for the DVK-1 and DVK-2 | optional | no | `BASIC 013`, 8192, `f5914b62061674c44dd281ccc829eb1e347faa38`, `93211ee0`, ideal |
| `dvk.focal` | FOCAL in ROM (058), for the DVK-1 and DVK-2 | optional | no | `FOCAL 058`, 8192, `4475ec055ceb45d368e1494af020049f2d2d0bd7`, `64ad598a`, ideal |

## Tandy TRS-80 Model 100 (`m100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `m100.rom` | TRS-80 Model 100: the ROM | optional | no | `Model 100 (m100rom.m12)`, 32768, `094dbc4ac5a4ea5cdf51a1ac581a40a9622bb25d`, `730a3611`, ideal |
| `m100.rom102` | Tandy 102: the ROM | optional | no | `Tandy 102 (m102rom.m12)`, 32768, `b6ede7735a361c80419f4c9c0e36e7d480c36d11`, `08e9f89c`, ideal |
| `m100.rom200` | Tandy 200: the ROM | optional | no | `Tandy 200 (t200rom.bin)`, 73728, `35d4e6a5fb8fc584419f57ec12b423f6021c0991`, `e3358b38`, ideal |
| `m100.rom_kc85` | Kyotronic 85: the ROM | optional | no | `Kyotronic 85 (kc85rom.bin)`, 32768, `9d18cb525580c9e071e23bc3c472380aa46356c0`, `8a9ddd6b`, ideal |
| `m100.rom_m10` | Olivetti M10: the ROM | optional | no | `Olivetti M10 (m10rom.m12)`, 32768, `d58867276213116a79f7074109b7d7ce02e8a3af`, `f0e8447a`, ideal |
| `m100.rom_pc8201a` | NEC PC-8201A: the ROM | optional | no | `NEC PC-8201A (pc8201rom.rom)`, 32768, `96f33ff235db3028bf5296052acedbc94437c596`, `30555035`, ideal |
| `m100.rom_pc8201` | NEC PC-8201: the ROM | optional | no | `NEC PC-8201 (3256a41-3b1 n 82 basic.rom0)`, 32768, `9886a973faa639ca9e0ba478790bab20e5163495`, `3dbaa484`, ideal |

## Tomy Tutor (`tutor`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tutor.rom` | Tomy Tutor: the system ROM | optional | no | `Tutor system (tutor1.bin)`, 32768, `ce60607c3038895e31915d41bb5cf71cb8522d7a`, `702c38ba`, ideal |
| `tutor.pyuuta` | Tomy Pyuuta: the system ROM | optional | no | `Pyuuta system (tomy29.7)`, 32768, `fa41c45cb6d3daf7435f2a82f77dfa286003255e`, `7553bb6a`, ideal |
| `tutor.pyuutajr` | Tomy Pyuuta Jr: the system ROM | optional | no | `Pyuuta Jr system (ipl.rom)`, 16384, `eebdc5c37d3b532edd5e5ca65eb785269ebd1ac0`, `2ca37e62`, ideal |
| `tutor.basic` | Tomy Tutor: the BASIC ROM | optional | no | `Tutor BASIC (tutor2.bin)`, 16384, `46a14a45f6f9e2c30663a2b87ce60c42768a78d0`, `05f228f5`, ideal |

## Osborne (`osborne`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `osborne.rom144` | Osborne 1 monitor ROM 1.44 | **required** | no | `3a10082-00rev-e.ud11`, 4096, `ee6a9cc9be3ddc5949d3379351c1d58a175ce9ac`, `c0596b14`, ideal |
| `osborne.font` | Osborne 1 character ROM (ROM 1.43 and 1.44) | **required** | no | `7a3007-00.ud15`, 2048, `b04459d377a70abc9155a5486003cb795342c801`, `6c1eab0d`, ideal |
| `osborne.rom143` | Osborne 1 monitor ROM 1.43 | optional | no | `rev1.43.ud11`, 4096, `c37b83f278d21e6e92d80f9c057b11f7f22d88d4`, `91a48e3c`, ideal |
| `osborne.rom140` | Osborne 1 monitor ROM 1.4 | optional | no | `rev1.40.ud11`, 4096, `0c60b97a3154a75868efc6370d26995eadc7d927`, `3d966335`, ideal |
| `osborne.font140` | Osborne 1 character ROM (ROM 1.4) | optional | no | `char.ua15`, 2048, `e1a59d87edd66e6c226102cb0688e9cb74dbb594`, `5297c109`, ideal |
| `osborne.executive` | Osborne Executive ROM 1.2 | optional | no | `execv12.ud18`, 8192, `2145a72da563bed1d6d455c77e48cc011a5f1153`, `70798c2f`, ideal |
| `osborne.vixen` | Osborne Vixen monitor ROM 1.04 | optional | no | `osborne 4 mon rom v1.04 3p40082-03 a0a9.4c`, 4096, `e6809fac23650bbb4689e58edc768d917d80a2df`, `5f1038ce`, ideal |
| `osborne.vixen.font` | Osborne Vixen character ROM | optional | no | `v1.00 l.1j`, 4096, `39f73afad68508c4b8a4d241c064f9978098d8f2`, `f97c50d9`, ideal |

## Kaypro (`kaypro`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `kaypro.rom149c` | Kaypro II ROM (81-149C) | **required** | no | `81-149c.u47`, 2048, `027fee2f5f17ba71a4738f00188e132e326536ff`, `1272aa65`, ideal |
| `kaypro.font` | Kaypro II and 4 character ROM (81-146) | **required** | no | `81-146.u43`, 2048, `5cb880083b94bd8220aac1f87d537db7cfeb9013`, `4cc7d206`, ideal |
| `kaypro.keyboard` | Kaypro keyboard ROM (8049) | **required** | no | `m5l8049.bin`, 2048, `aa7cd3f476466203294675d56098dff45952b9b0`, `dc772f80`, ideal |
| `kaypro.rom232` | Kaypro 4 ROM (81-232) | optional | no | `81-232.u47`, 4096, `cd9f45cc3546bcaad7254b92c5d501c40e2ef0b2`, `4918fb91`, ideal |
| `kaypro.font84` | Kaypro 10 and 2X character ROM (81-235) | optional | no | `81-235.u9`, 4096, `8a597000cce1a7e184abfb7bebcb564c6bf24fb7`, `5f72da5b`, ideal |
| `kaypro.rom188` | Kaypro 10 ROM 1.9 (81-188) | optional | no | `81-188.u42`, 4096, `47004f8c6e17407e4f8d613c9520f9316716d9e2`, `6cbd6aa0`, ideal |
| `kaypro.rom292a` | Kaypro 2X ROM (81-292A) | optional | no | `81-292a.u34`, 4096, `82711289d19e9b165e35324da010466d225e503a`, `241f27a5`, ideal |

## Epson QX-10 (`qx10`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `qx10.ipl006` | QX-10 ROM, version 006 | **required** | no | `ipl006.bin`, 2048, `67cc0ae5055d472aa42eb40cddff6da69ffc6553`, `3155056a`, ideal |
| `qx10.font` | QX-10 character ROM | **required** | no | `qga.2e`, 4096, `9b96f6d78cfd402f8aec7c063ffb70a21b78eff0`, `4120b128`, ideal |
| `qx10.keyboard` | QX-10 keyboard ROM (8049) | **required** | no | `mbl8049h.5a`, 2048, `26b7f447acfe2c605dbe0fc98e6c777f0fa8a94d`, `8615e159`, ideal |
| `qx10.ipl003` | QX-10 ROM, version 003 | optional | no | `ipl003.bin`, 2048, `cc8c7d1aa0cca8f9753d40698b2dc6802fd5f890`, `3cbc4008`, ideal |
| `qx16.ipl` | QX-16 ROM for its Z80, version 3.1H | optional | no | `IPL3.1H.BIN`, 8192, `a1439c0cd1b1c5a30ae08ed3d439acbfc1b0759b`, `917da126`, ideal |
| `qx16.bios` | QX-16 BIOS for its 8088, version 2.26H | optional | no | `BIOS.2.26H.BIN`, 16384, `2999423882bd4b6e33fa2f40e1c2677bc103a79b`, `3d5deb8e`, ideal |
| `qx16.font` | QX-16 video emulation board, characters | optional | no | `ICRT-CHARGEN.BIN`, 8192, `0e1663eedd50d4990dbc2a7c6497b27180b49582`, `e2ef440c`, ideal |

## DAI (`dai`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dai.rom` | DAI BASIC V1.1, &C000 | **required** | no | `DAI BASIC V1.1, &C000`, 8192, `6bbe2336c717354beab2ae201debeb4fd055bdcb`, `ca71a7d5`, ideal |
| `dai.bank0` | DAI BASIC V1.1, bank 0 | **required** | no | `DAI BASIC V1.1, bank 0`, 4096, `3d1824a1f273882f934249ef3cb1b38ef99de7b9`, `fa7d39ac`, ideal |
| `dai.bank1` | DAI BASIC V1.1, bank 1 | **required** | no | `DAI BASIC V1.1, bank 1`, 4096, `523656f0a9d98888cd3e2bd66886c589e9ae75b4`, `cb5809f2`, ideal |
| `dai.bank2` | DAI BASIC V1.1, bank 2 | **required** | no | `DAI BASIC V1.1, bank 2`, 4096, `573d65dc82321970dcaf81d7638a02252ea18a7a`, `03f72d4a`, ideal |
| `dai.bank3` | DAI BASIC V1.1, bank 3 | **required** | no | `DAI BASIC V1.1, bank 3`, 4096, `96fc3cc4b8a2873f0d044bd8033d1e7b7197dd97`, `c475c96f`, ideal |
| `dai.characters` | DAI character generator | **required** | no | `DAI character generator`, 4096, `24119b2984ab4e50dc0dabae1065ff6d6c1f237d`, `a9f5b30b`, ideal |

## Aamber Pegasus (`pegasus`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pegasus.mon11` | Aamber Pegasus Monitor 1.1 (machine 2674) | **required** | no | `Aamber Pegasus Monitor 1.1 (machine 2674)`, 4096, `8199643749fb40fb8be05e9f311c75620ca939b1`, `1640ff7e`, ideal |
| `pegasus.mon23a` | Aamber Pegasus Monitor 2.3A (machine 2569) | optional | no | `Aamber Pegasus Monitor 2.3A (machine 2569)`, 4096, `adbde27e69b38b29ff89bacf28d0240a8e5d90f3`, `248e62c9`, ideal |
| `pegasus.mon23` | Aamber Pegasus Monitor 2.3 (machine 2601) | optional | no | `Aamber Pegasus Monitor 2.3 (machine 2601)`, 4096, `9950cba08996931b9d5a3368b44c7309638b4e08`, `0e024222`, ideal |
| `pegasus.mon22b` | Aamber Pegasus Monitor 2.2B (machine 2856) | optional | no | `Aamber Pegasus Monitor 2.2B (machine 2856)`, 4096, `f215e51aa8df6aed99c10f3df6a3589cb9f63d46`, `a47b0308`, ideal |
| `pegasus.mon22` | Aamber Pegasus Monitor 2.2 (machine 2856) | optional | no | `Aamber Pegasus Monitor 2.2 (machine 2856)`, 4096, `3719eecc347e158dd027ea7aa8a068cdafc00d9b`, `5f5f688a`, ideal |
| `pegasus.mon11b` | Aamber Pegasus Monitor 1.1 (machine 2669) | optional | no | `Aamber Pegasus Monitor 1.1 (machine 2669)`, 4096, `3ac96935668f5e53799c90db5140393c2ef9ce36`, `f3ee23c8`, ideal |
| `pegasus.mon11a` | Aamber Pegasus Monitor 1.1 (machine 2569) | optional | no | `Aamber Pegasus Monitor 1.1 (machine 2569)`, 4096, `3c434601120870c888944ecd9ade5186432ddbc2`, `07b92002`, ideal |
| `pegasus.mon10` | Aamber Pegasus Monitor 1.0 (machine 2569) | optional | no | `Aamber Pegasus Monitor 1.0 (machine 2569)`, 4096, `a4f6bbe5def0268cc49ee7045616a39017dd8052`, `910fc930`, ideal |
| `pegasus.characters` | Aamber Pegasus character generator (MCM66710) | **required** | no | `Aamber Pegasus character generator (MCM66710)`, 2048, `7b9fee0c8ef2605b85d12b6d9fe8feb82418c63a`, `5a25144b`, ideal |

## UT-88 and Micro-80 (`ut88`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ut88.font` | UT-88 character generator | **required** | no | `UT-88 character generator`, 2048, `357efbb295cd9e47fa97d4d03f4f1859a915b5c3`, `874b4d29`, ideal |
| `ut88.monitor_f` | UT-88 monitor: Monitor F | **required** | no | `UT-88 monitor: Monitor F`, 2048, `a5808a4f68fb10eb7f17f2a05c3b8479fec0e05d`, `f433202e`, ideal |
| `ut88.monitor_0` | UT-88 first module monitor: Monitor 0 | optional | no | `UT-88 first module monitor: Monitor 0`, 1024, `16b71b3051a800386d664dbcc5983b783475d0c6`, `ce9213ee`, ideal |
| `ut88.monitor_micro80` | Micro-80 monitor: As published (1983) | optional | no | `Micro-80 monitor: As published (1983)`, 2048, `6bd3e396539a15e2ccffa7486cae06ef6ddd1d03`, `63a4b72a`, ideal |
| `ut88.monitor_micro80rk` | Micro-80 monitor: The Radio-86RK's, adapted | optional | no | `Micro-80 monitor: The Radio-86RK's, adapted`, 2048, `4c866e7463691b36e3f807620505f5602b154856`, `8941c1c8`, ideal |
| `ut88.monitor_radio99` | Radio-99DM monitor: Radio-99DM | optional | no | `Radio-99DM monitor: Radio-99DM`, 2048, `c8233c72548bc79846b9d998766a10df349c5bda`, `5415d847`, ideal |
| `ut88.monitor_kristall2` | Kristall-2 monitor: Kristall-2 | optional | no | `Kristall-2 monitor: Kristall-2`, 2048, `8ce5158def7fca91ec7e11efbb10aa5d70b7c36d`, `e1b5c60f`, ideal |
| `ut88.calculator` | UT-88 first module: calculator ROM | optional | no | `UT-88 first module: calculator ROM`, 2048, `36254ad0dae6324c7031a77d094cd8554e0fbee7`, `e3ca95ac`, ideal |
| `ut88.font_micro80` | Micro-80 character generator | optional | no | `Micro-80 character generator`, 2048, `761319cc6747661b33e84aa449cec83800543b5b`, `43eb72bb`, ideal |
| `ut88.font_kristall2` | Kristall-2 character generator | optional | no | `Kristall-2 character generator`, 2048, `830c38735dcb1c8a271fa0027f94b4e034848fc8`, `9661c9f5`, ideal |

## Applix 1616 (`applix`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `applix.45a.even` | Applix 1616/OS 4.5a, even bytes | **required** | no | `Applix 1616/OS 4.5a`, 65536, `5223833a357f90b147f25826c01713269fc1945f`, `9dfb3224`, ideal |
| `applix.45a.odd` | Applix 1616/OS 4.5a, odd bytes | **required** | no | `Applix 1616/OS 4.5a`, 65536, `e0a38c8d0d38d84955c1de3f6a7d56ce06b063f6`, `951bd441`, ideal |
| `applix.44a.even` | Applix 1616/OS 4.4a, even bytes | optional | no | `Applix 1616/OS 4.4a`, 65536, `4df504bbf6fc5dad76c29e9657bfa556500420a6`, `4a1a90d3`, ideal |
| `applix.44a.odd` | Applix 1616/OS 4.4a, odd bytes | optional | no | `Applix 1616/OS 4.4a`, 65536, `ff16fe9e2c99a1ffc855baf89278a97a2a2e881a`, `ef619994`, ideal |
| `applix.43a.even` | Applix 1616/OS 4.3a, even bytes | optional | no | `Applix 1616/OS 4.3a`, 65536, `c46f2a98470d2d09cf9f9eec0f4096ab762407b5`, `c09b9ff8`, ideal |
| `applix.43a.odd` | Applix 1616/OS 4.3a, odd bytes | optional | no | `Applix 1616/OS 4.3a`, 65536, `42c4cc6e3e78b6a5320f9d9c858fc9f4e6220857`, `071a2505`, ideal |
| `applix.40c.even` | Applix 1616/OS 4.0c, even bytes | optional | no | `Applix 1616/OS 4.0c`, 65536, `e0f4eba0cb8d273ba681b9d2c6d4b1beff9ef325`, `6a517b5d`, ideal |
| `applix.40c.odd` | Applix 1616/OS 4.0c, odd bytes | optional | no | `Applix 1616/OS 4.0c`, 65536, `d7d329aa7fe9f4418de0cdf813b61e70243e0e77`, `7851651f`, ideal |
| `applix.30b.even` | Applix 1616/OS 3.0b, even bytes | optional | no | `Applix 1616/OS 3.0b`, 65536, `e0e7a1dd176c1cbed063df1c405821c261d48f3a`, `fb9198c3`, ideal |
| `applix.30b.odd` | Applix 1616/OS 3.0b, odd bytes | optional | no | `Applix 1616/OS 3.0b`, 65536, `3451b2cae87a9ccee5f579fd1d49cf52d9f97b83`, `a279e1d7`, ideal |
| `applix.24a.even` | Applix 1616/OS 2.4a, even bytes | optional | no | `Applix 1616/OS 2.4a`, 32768, `b32db6a06c8a3c544210ba9faba7c49497c504fb`, `b155830b`, ideal |
| `applix.24a.odd` | Applix 1616/OS 2.4a, odd bytes | optional | no | `Applix 1616/OS 2.4a`, 32768, `07111f46386494ed3f426c1e50308f0209587f06`, `6d9fc0e0`, ideal |
| `applix.ssdcc` | Applix disk controller card 2.2 | **required** | no | `Applix disk controller card 2.2`, 32768, `fc27d92c34f231345a387b06670f36f8c1705856`, `6d8e413a`, ideal |

## Transam Triton (`triton`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `triton.vducontrol` | Triton VDU control PROM | **required** | no | `Triton VDU control PROM`, 256, `3db409fe7e3e9fc350acd5500594965c5f2bb5be`, `ad5d426e`, ideal |
| `triton.characters` | Triton character generator (RO-3-2513) | **required** | no | `Triton character generator (RO-3-2513)`, 512, `b18aae0a2d4f92f5a7e22640719bbc4652f3f4ee`, `a7e567fc`, ideal |
| `triton.graphics` | Triton graphics PROM | **required** | no | `Triton graphics PROM`, 512, `b6ec6543acacab544e8568f700a1b581025897a1`, `77364e43`, ideal |
| `triton.lowercase` | Triton lower case PROM | **required** | no | `Triton lower case PROM`, 512, `7d5a907f97df1f7f7379df3eedbd36c5c071abd1`, `fd677f54`, ideal |
| `triton.monitor72a` | Triton monitor 7.2, first half | **required** | no | `Triton monitor 7.2, first half`, 1024, `40fd2d435879dbb4931eec1c091c8c7531a1a96f`, `0ea43528`, ideal |
| `triton.monitor72b` | Triton monitor 7.2, second half | **required** | no | `Triton monitor 7.2, second half`, 1024, `bfc9c68dc8e86503c5ecacd454b633f95b407727`, `0e75d714`, ideal |
| `triton.trap21a` | Triton TRAP 2.1, part 1 | **required** | no | `Triton TRAP 2.1, part 1`, 1024, `6b7a5b9f75432c012f1cc37ad3fe82d92adcd1e7`, `115d1c80`, ideal |
| `triton.basic72a` | Triton BASIC 7.2, part 1 | **required** | no | `Triton BASIC 7.2, part 1`, 1024, `f56ad2af91f25b86737f70c25e08d3aa358eb009`, `d0713894`, ideal |
| `triton.trap21b` | Triton TRAP 2.1, part 2 | **required** | no | `Triton TRAP 2.1, part 2`, 1024, `e89b087630bf1deb4542a2ab6d697047430bd8a1`, `c8d4ba47`, ideal |
| `triton.basic72b` | Triton BASIC 7.2, part 2 | **required** | no | `Triton BASIC 7.2, part 2`, 1024, `103cbf0a9f8706cf6a8e0e759bab587636a4fff6`, `7604032f`, ideal |
| `triton.trap21c` | Triton TRAP 2.1, part 3 | **required** | no | `Triton TRAP 2.1, part 3`, 1024, `95dac006c1e22bb9e820d9aee9b0ab0fdc745045`, `ad383c51`, ideal |
| `triton.basic72c` | Triton BASIC 7.2, part 3 | **required** | no | `Triton BASIC 7.2, part 3`, 1024, `6cb76813a3604c4fcc689fdf861b9e1de361f3fa`, `1255fb1e`, ideal |
| `triton.trap21d` | Triton TRAP 2.1, part 4 | **required** | no | `Triton TRAP 2.1, part 4`, 1024, `9ad965f17589490753fb81e7781dc1bf4c82663d`, `cf0c1358`, ideal |
| `triton.basic72d` | Triton BASIC 7.2, part 4 | **required** | no | `Triton BASIC 7.2, part 4`, 1024, `da0b185707fe30596b25a560709a1eeb535070ed`, `df2db6a1`, ideal |
| `triton.trap21e` | Triton TRAP 2.1, part 5 | **required** | no | `Triton TRAP 2.1, part 5`, 1024, `e4cbd7b852ecd4fe46557efa0b3b2db24f83d5a1`, `211e5173`, ideal |
| `triton.basic72e` | Triton BASIC 7.2, part 5 | **required** | no | `Triton BASIC 7.2, part 5`, 1024, `5d1758a4cf6741e1e5ef6f655f21a4704ac72125`, `9fc0a643`, ideal |
| `triton.trap21f` | Triton TRAP 2.1, part 6 | **required** | no | `Triton TRAP 2.1, part 6`, 1024, `4218328b697d52a5b85cf3c0280e0e097af3bf44`, `5f45fe51`, ideal |
| `triton.basic72f` | Triton BASIC 7.2, part 6 | **required** | no | `Triton BASIC 7.2, part 6`, 1024, `146ff347d893d4aba4148fc2ce88bbe08abab479`, `002723ad`, ideal |
| `triton.trap21g` | Triton TRAP 2.1, part 7 | **required** | no | `Triton TRAP 2.1, part 7`, 1024, `17e01b3a9b0a358cc483952d25a92823ced15698`, `455e3212`, ideal |
| `triton.basic72g` | Triton BASIC 7.2, part 7 | **required** | no | `Triton BASIC 7.2, part 7`, 1024, `dde0d26713b3a346c8bbcff9c40e2c1d448fb8d5`, `b43d50de`, ideal |
| `triton.trap21h` | Triton TRAP 2.1, part 8 | **required** | no | `Triton TRAP 2.1, part 8`, 1024, `fdae9a762d10be5a69e0c5f889ffc86d370b2ae4`, `4fc2666d`, ideal |
| `triton.basic72h` | Triton BASIC 7.2, part 8 | **required** | no | `Triton BASIC 7.2, part 8`, 1024, `7f18375147eb18f90b15606cd9b1578fd3fb3e76`, `2af7f180`, ideal |
| `triton.monitor41` | Triton monitor 4.1 | optional | no | `Triton monitor 4.1`, 1024, `0e92fa1c0a1327dd77b6f9403a5f34aa8b464e9b`, `2228040d`, ideal |
| `triton.basic41a` | Triton BASIC 4.1, first half | optional | no | `Triton BASIC 4.1, first half`, 1024, `bcd2705be359eb727f00ae54562afd75028ee34f`, `468264b0`, ideal |
| `triton.basic41b` | Triton BASIC 4.1, second half | optional | no | `Triton BASIC 4.1, second half`, 1024, `a49bf12a1f11d9c04ef30b4ca0278782e93bd95c`, `858aa55c`, ideal |
| `triton.humbug51a` | Triton Humbug 5.1, first half | optional | no | `Triton Humbug 5.1, first half`, 1024, `b2e4dc177676c528c5f11518e0d0d4b40385be25`, `502a7b4f`, ideal |
| `triton.basic51a` | Triton BASIC 5.1, first half | optional | no | `Triton BASIC 5.1, first half`, 1024, `1467e35aa8e4d5c7e73a7b5bc0d1ef06ef1e0b4b`, `08830f6f`, ideal |
| `triton.basic51b` | Triton BASIC 5.1, second half | optional | no | `Triton BASIC 5.1, second half`, 1024, `a7aa5b900f33a4e7e973ccf4fc07cc7b02dbd336`, `4470590a`, ideal |
| `triton.humbug51b` | Triton Humbug 5.1, second half | optional | no | `Triton Humbug 5.1, second half`, 1024, `c672ce87944a91f481c66202b7f1109348c3c6d1`, `6d47d54e`, ideal |
| `triton.humbug52a` | Triton Humbug 5.2, first half | optional | no | `Triton Humbug 5.2, first half`, 1024, `ad0561c51b20684e49b180fb5d2535e2cf0e05e7`, `9020f7ed`, ideal |
| `triton.humbug52b` | Triton Humbug 5.2, second half | optional | no | `Triton Humbug 5.2, second half`, 1024, `37f5c09e43f84227e6b4b76e02ba95721dcbf2f1`, `47bc3961`, ideal |

## Powertran Cortex (`cortex`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cortex.basic1` | Cortex BASIC, IC47 | **required** | no | `Cortex BASIC, IC47`, 8192, `340829dcb7a65f2e830fd5aff82a312e3ed7918f`, `bdb8c7bd`, ideal |
| `cortex.basic2` | Cortex BASIC, IC46 | **required** | no | `Cortex BASIC, IC46`, 8192, `00a42fe556d4ffe1f85b2ce369f544b07fbd06d9`, `4de459ea`, ideal |
| `cortex.basic3` | Cortex BASIC, IC45 | **required** | no | `Cortex BASIC, IC45`, 8192, `4e20c3f0b7546b803da4805cd3b8616f96c3d923`, `b0c9b6e8`, ideal |
| `cortex.forth1` | Cortex FIG-Forth, IC47 | optional | no | `Cortex FIG-Forth, IC47`, 8192, `0dcc7404c38aa0ae913101eb0aa98da82104b5d4`, `999034be`, ideal |
| `cortex.forth2` | Cortex FIG-Forth, IC46 | optional | no | `Cortex FIG-Forth, IC46`, 8192, `0f1680e941ef60bb9bde9a4b843b78f30dff3202`, `8eca54cc`, ideal |

## Polycorp Poly (`poly1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `poly1.system34` | Poly system ROM of BASIC 3.4 (bios.u86) | **required** | no | `Poly system ROM of BASIC 3.4 (bios.u86)`, 4096, `103dce01a86a47e7e235c9d2f820fa1501ab9800`, `fc97cc6a`, ideal |
| `poly1.basic34_1` | Poly BASIC 3.4, 1 of 4 (bas1.u92) | **required** | no | `Poly BASIC 3.4, 1 of 4 (bas1.u92)`, 4096, `8d2d0980afb8c447cf235325e4dc15ed2a200f16`, `04d96d81`, ideal |
| `poly1.basic34_2` | Poly BASIC 3.4, 2 of 4 (bas2.u91) | **required** | no | `Poly BASIC 3.4, 2 of 4 (bas2.u91)`, 4096, `0b37f2dfa241fac1bf06ca93b19e44a660c7758e`, `3e12f823`, ideal |
| `poly1.basic34_3` | Poly BASIC 3.4, 3 of 4 (bas3.u90) | **required** | no | `Poly BASIC 3.4, 3 of 4 (bas3.u90)`, 4096, `d22edea312567596b4ef92290ffe52a25de01487`, `22759a84`, ideal |
| `poly1.basic34_4` | Poly BASIC 3.4, 4 of 4 (bas4.u89) | **required** | no | `Poly BASIC 3.4, 4 of 4 (bas4.u89)`, 4096, `4e41ea2ec127b9ed277f5a62d52cb3432d64aa84`, `30650d92`, ideal |
| `poly1.system23` | Poly system ROM of BASIC 2.3 (plrt16v3e9.u86) | optional | no | `Poly system ROM of BASIC 2.3 (plrt16v3e9.u86)`, 4096, `b642c281e54ad9698cfaec19508ae8b4df50c296`, `f7e3aa86`, ideal |
| `poly1.basic23_1` | Poly BASIC 2.3, 1 of 4 (v3bas1.u92) | optional | no | `Poly BASIC 2.3, 1 of 4 (v3bas1.u92)`, 4096, `af1a73434c9f5524c5a1a5e19d06500ad1b643d1`, `ee25fe89`, ideal |
| `poly1.basic23_2` | Poly BASIC 2.3, 2 of 4 (v3bas2.u91) | optional | no | `Poly BASIC 2.3, 2 of 4 (v3bas2.u91)`, 4096, `54e71e34b55a5ee41a9e0da05d9c9cbcb2fb80c2`, `6ca4a8b5`, ideal |
| `poly1.basic23_3` | Poly BASIC 2.3, 3 of 4 (v3bas3.u90) | optional | no | `Poly BASIC 2.3, 3 of 4 (v3bas3.u90)`, 4096, `214aab19e096ddfd417993d48c11f81ec139fef3`, `6021fc00`, ideal |
| `poly1.basic23_4` | Poly BASIC 2.3, 4 of 4 (v3bas4.u89) | optional | no | `Poly BASIC 2.3, 4 of 4 (v3bas4.u89)`, 4096, `41482517a5dfc64f3728732b3907cee636674de4`, `df071e52`, ideal |
| `poly1.system31` | Poly system ROM of BASIC 3.1 (sys31.u86) | optional | no | `Poly system ROM of BASIC 3.1 (sys31.u86)`, 4096, `934f84a7a99a76b0a017379a6ecd8a8e444cd085`, `fb54c36e`, ideal |
| `poly1.basic31_1` | Poly BASIC 3.1, 1 of 4 (bas1.u92) | optional | no | `Poly BASIC 3.1, 1 of 4 (bas1.u92)`, 4096, `330d31b5c90c82c08c62e2df40669ca62c8fffed`, `340b7d75`, ideal |
| `poly1.basic31_2` | Poly BASIC 3.1, 2 of 4 (bas2.u91) | optional | no | `Poly BASIC 3.1, 2 of 4 (bas2.u91)`, 4096, `7da2663f253031a587705b9db9a18e93ba4db2cf`, `45152d26`, ideal |
| `poly1.basic31_3` | Poly BASIC 3.0 and 3.1, 3 of 4 (bas3.u90) | optional | no | `Poly BASIC 3.0 and 3.1, 3 of 4 (bas3.u90)`, 4096, `7912a9da29d682bb5922f3adf6136b4efc0494dc`, `a6f70e62`, ideal |
| `poly1.basic31_4` | Poly BASIC 3.1, 4 of 4 (bas4.u89) | optional | no | `Poly BASIC 3.1, 4 of 4 (bas4.u89)`, 4096, `d413490d043845ce4a9cf5cc70bd92ddc931c837`, `72d21cea`, ideal |
| `poly1.system30` | Poly system ROM of BASIC 3.0 (plrt17-5-11-84.u86) | optional | no | `Poly system ROM of BASIC 3.0 (plrt17-5-11-84.u86)`, 4096, `005584310f1c689a9b1bb549989c5fedabead6c4`, `896165dd`, ideal |
| `poly1.basic30_1` | Poly BASIC 3.0, 1 of 4 (bas1-12-12-84.u92) | optional | no | `Poly BASIC 3.0, 1 of 4 (bas1-12-12-84.u92)`, 4096, `e801db28419eedf6eebdbb5a7eb551ba36c43cd6`, `a3791342`, ideal |
| `poly1.basic30_2` | Poly BASIC 3.0, 2 of 4 (bas2-12-12-84.u91) | optional | no | `Poly BASIC 3.0, 2 of 4 (bas2-12-12-84.u91)`, 4096, `71c47a0d3dba096a6a79300edf56ffedce276ac6`, `3bb5849e`, ideal |
| `poly1.basic30_4` | Poly BASIC 3.0, 4 of 4 (bas4-12-12-84.u89) | optional | no | `Poly BASIC 3.0, 4 of 4 (bas4-12-12-84.u89)`, 4096, `3ec5cc49a426fc921bbadb2bcc1b86b4768627fa`, `8f736cee`, ideal |
| `poly1.systemdev` | Poly system ROM of the development Poly (slrt15_00f9.bin) | optional | no | `Poly system ROM of the development Poly (slrt15_00f9.bin)`, 4096, `c5c74b0f66e8969c12db03899244e18228be38eb`, `046a9aef`, ideal |
| `poly1.proteus` | Proteus ROM, version 3.0 (proteusv30) | **required** | no | `Proteus ROM, version 3.0 (proteusv30)`, 4096, `b00a4c13cb3bb5b1a7b5eabdc0cb0415de001d4d`, `c4c205fe`, ideal<br>`the same, as read from the chip`, 4096, `f73aff8b3d85448f603a2fe807e3a7e02550db27`, `ad02dc36`, ideal |

## Tiki Data Tiki 100 and Kontiki 100 (`tiki100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tiki100.203w` | Tiki 100 monitor ROM 2.03 W | **required** | no | `Tiki 100 monitor ROM 2.03 W`, 8192, `96336633ecaf1b2190c36c43295ac9f785d1f83a`, `79662476`, ideal |
| `tiki100.135` | Tiki 100 monitor ROM 1.35 | optional | no | `Tiki 100 monitor ROM 1.35`, 8192, `14d622fd843833faec346bf5357d7576061f5a3d`, `7dac5ee7`, ideal |
| `tiki100.130` | Kontiki 100 monitor ROM 1.30 | optional | no | `Kontiki 100 monitor ROM 1.30`, 8192, `d140706bb7fc8b1fbb37180d98921f5bdda73cf9`, `c482dcaf`, ideal |

## Triumph-Adler alphaTronic PC (`alphatronic`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `alphatronic.basic` | alphaTronic PC BASIC 5.11 | **required** | no | `alphaTronic PC BASIC 5.11`, 24576, `b332dea0a2d3bb2978b8422eb0723960388bb467`, `ceea4cb3`, ideal |
| `alphatronic.monitor` | alphaTronic PC monitor | **required** | no | `alphaTronic PC monitor`, 8192, `6010bade6a21975636383179903b58a4ca415e49`, `e337db3b`, ideal |
| `alphatronic.german_characters` | alphaTronic PC character ROM, German | **required** | no | `alphaTronic PC character ROM, German`, 4096, `8e70f77cfe3eb2ec2051f660518da5c9d409119a`, `00796934`, ideal |
| `alphatronic.characters` | alphaTronic PC character ROM, ASCII | optional | no | `alphaTronic PC character ROM, ASCII`, 4096, `35ba31c58a10d5bd1bdb202717792ca021dbe1a8`, `61f38814`, ideal |
| `alphatronic.bicom_basic` | alphaTronic PC BASIC with BiCom graphics | optional | no | `alphaTronic PC BASIC with BiCom graphics`, 32768, `f4727d1c5f1e5a2ce3a72e38aa37680d23b8e050`, `7fc5aa41`, ideal |
| `alphatronic.bicom_monitor` | alphaTronic PC monitor for BiCom graphics | optional | no | `alphaTronic PC monitor for BiCom graphics`, 8192, `ef835ae46b3fdfe6a6f394971396a577528e7b5a`, `446b4235`, ideal |
| `alphatronic.bicom_characters` | alphaTronic PC character ROM for BiCom graphics | optional | no | `alphaTronic PC character ROM for BiCom graphics`, 4096, `3e6c6f8c85d3a5d0735edfec52709c5670ff1646`, `543e3ee8`, ideal |

## NABU Personal Computer (`nabu`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `nabu.reva` | NABU PC ROM, revision A | **required** | no | `NABU PC ROM, revision A`, 4096, `57e5f34645df06d7cb6c202a6d35a442776af2cb`, `8110bde0`, ideal |
| `nabu.keyboard` | NABU PC keyboard ROM | **required** | no | `NABU PC keyboard ROM, revision A`, 2048, `2f6ff63ca2f2ac90f3e03ef4f2b79883205e8a4e`, `eead3abc`, ideal<br>`NABU PC keyboard ROM, revision B`, 2048, `5b0cb3da5b4afcae321c2a557e328c416b107dd7`, `7d6ebc61`, ideal |
| `nabu.ver14` | NABU PC ROM, version 14 (disks) | optional | no | `NABU PC ROM, version 14`, 4096, `d713abd5d387a63a287d4ea51196ba5de42db052`, `ca5e1ae9`, ideal<br>`NABU PC ROM, version 14, patched`, 4096, `18bded296a53719e808375510c9aedcdfb370d5c`, `4935218f`, ideal |
| `nabu.ver17` | NABU PC ROM, version 17 | optional | no | `NABU PC ROM, version 17`, 4096, `1b9533c709604a21aa5fcc32071d0b0630e89c20`, `24d4f1fa`, ideal |
| `nabu.revb` | NABU PC ROM, revision B | optional | no | `NABU PC ROM, revision B`, 8192, `bf2f1eb5d9f5a8e9d022ce0056f2a5a8526b830e`, `3088f21b`, ideal |
| `nabu.ver29` | NABU PC ROM, version 29 | optional | no | `NABU PC ROM, version 29`, 8192, `dd10ad6e0a59c54561335272d3c808b0543ba0ef`, `3c484e3d`, ideal |

## Research Machines 380Z (`rm380z`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rm380z.cos40` | 380Z COS 4.0B/M | **required** | no | `COS 4.0B/M`, 4096, `0b29cb2a3b7eaa3770b34f08c4fd42844f42700f`, `1f0b3a5c`, ideal |
| `rm380z.cos40_f600` | 380Z COS 4.0B/M, &F600 | **required** | no | `COS 4.0B/M, &F600`, 1024, `490a0c834b0da392daf782edc7d51ca8f0668b1a`, `e3397d9d`, ideal |
| `rm380z.cos40_1c00` | 380Z COS 4.0B/M, &1C00 | **required** | no | `COS 4.0B/M, &1C00`, 512, `9689c1c1faa62c56def999cbedbbb0c8d928dcff`, `0f759f44`, ideal |
| `rm380z.characters` | 380Z VDU-80 character ROM | **required** | no | `C-GEN-22`, 2048, `289a919871d30c5e832d22244bcac1dcfd544baa`, `1b67127f`, ideal |
| `rm380z.cos34` | 380Z COS 3.4E/M | optional | no | `COS 3.4E/M`, 4096, `3177b28793d5a348c94fd0ae6393d74e2e9a8662`, `20e2ddf4`, ideal |
| `rm380z.cos34_characters` | 380Z VDU-40 character generator (SN74S262) | optional | no | `SN74S262, drawn by hand`, 1280, `1234558418a5c7a9823d54a93d0c7f63bd8a490a`, `6896d319`, ideal |

## Research Machines LINK 480Z (`rm480z`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rm480z.fv20_0` | 480Z firmware 2.0 (ROS 2.2B, BASIC 5.4B), chip 0 | **required** | no | `FV2.0, chip 0`, 16384, `1c063b842699dc0ad85a5a5f337f2864497f9c0f`, `a0f02d8a`, ideal |
| `rm480z.fv20_1` | 480Z firmware 2.0 (ROS 2.2B, BASIC 5.4B), chip 1 | **required** | no | `FV2.0, chip 1`, 16384, `7fdd772d4251dbf951a687d184ed787cfe21212b`, `2a93ca6e`, ideal |
| `rm480z.characters` | 480Z character ROM | **required** | no | `CG06`, 8192, `a7266357eb9be849f77a97ff3013b236c0af8289`, `15d40f7e`, ideal |
| `rm480z.ros12` | 480Z ROS 1.2B | optional | no | `ROS 1.2B`, 8192, `c96d4b7eedadb0fb8e3732b6ba3e898e123c393f`, `37e93287`, ideal |
| `rm480z.basic54_0` | 480Z BASIC 5.4B, chip 0 | optional | no | `BASIC 5.4B, chip 0`, 16384, `ffce5e59788cd492937e85b368b71e8a5a2aaa9c`, `64759792`, ideal |
| `rm480z.basic54_1` | 480Z BASIC 5.4B, chip 1 | optional | no | `BASIC 5.4B, chip 1`, 16384, `dc20df0fcfefc5e2682b47e7ce454043dc593cd8`, `adce35df`, ideal |
| `rm480z.basic54_2` | 480Z BASIC 5.4B, chip 2 | optional | no | `BASIC 5.4B, chip 2`, 16384, `04c5f17120ee085c013e600b77ca63cbb138aa4d`, `5a455fc8`, ideal |

## PK8000 (Vesta, Hobby, Sura) (`pk8000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pk8000.hobby` | PK8000 Hobby ROM | **required** | no | `PK8000 Hobby ROM`, 16384, `0d86e6e4be8d1aa389bfa9dd79e3604a356729f7`, `a25b4b2c`, ideal |
| `pk8000.vesta` | PK8000 Vesta ROM | optional | no | `PK8000 Vesta ROM`, 16384, `4bc5873066124bd926c3c6aa2fd1a062c87af339`, `fbf7e2cc`, ideal |
| `pk8000.fdc` | PK8000 disk interface ROM | optional | no | `PK8000 disk interface ROM`, 8192, `fab73251b85857aaa08d3730f228312103e7e11b`, `3d79a8a3`, ideal |
| `pk8000.ide` | PK8000 IDE interface ROM, with CP/M | optional | no | `PK8000 IDE BIOS 1.5`, 9322, `31aefc70f539a05b3c94190a934b4708343ddb9c`, `af9a561a`, ideal |

## SpecNext ZX Spectrum Next (`specnext`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `specnext.rom48` | ZX Spectrum 48K ROM | **required** | yes | `48K ROM`, 16384, `5ea7c2b824672e914525d1d5c419d71b84a426a2`, `ddee531f`, ideal |
| `specnext.boot` | ZX Spectrum Next boot ROM, for the full start | optional | no | `3.02.04, a release candidate`, 8192, `acf5112e831be8c73952b8513fab33a427e88cf8`, `95118eb6`, ideal |

## Samsung SPC-1000 (`spc1000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `spc1000.rom` | SPC-1000 ROM | **required** | no | `SPC-1000 ROM (monitor and HuBASIC 1.0)`, 32768, `8eb32e147c17a6d0f947b8bb3c6844750a7b64a8`, `240426be`, ideal |
| `spc1500-ipl.rom` | SPC-1500 IPL ROM | optional | no | `SPC-1500 IPL ROM`, 32768, `01e4cbe8baad72effbbe01addd477c5b0ec85c16`, `80d0704a`, ideal |
| `spc1500-basic.rom` | SPC-1500 BASIC ROM | optional | no | `SPC-1500 BASIC ROM`, 32768, `fb874ea7d20078726682f2d0e03ea0d1f8bdbb07`, `f48328e1`, ideal |
| `ss150fnt.bin` | SPC-1500 characters | optional | no | `SPC-1500 characters`, 8192, `2a93582fcccf9e40b99ae238ce585d189afe9a5a`, `affdc5c0`, ideal |
| `ss151fnt.bin` | SPC-1500 Korean first letters | optional | no | `SPC-1500 Korean first letters`, 8192, `2adf7816206dc74b9f0d32cb3b56cbab31fa6044`, `83c2eb8d`, ideal |
| `ss152fnt.bin` | SPC-1500 Korean vowels | optional | no | `SPC-1500 Korean vowels`, 8192, `c9a02756107083bf602ae7c90cfe29b8b964e0df`, `f4a5a590`, ideal |
| `ss153fnt.bin` | SPC-1500 Korean last letters | optional | no | `SPC-1500 Korean last letters`, 8192, `34bfacc855c3846744cd586c150c72e5cbe948b0`, `8677d5fa`, ideal |

## CCE MC-1000 (`mc1000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mc1000.ic17` | MC-1000 ROM, &C000 | **required** | no | `MC-1000 ROM, &C000`, 8192, `9480270e67a5db2e7de8bc5c8b9e0bb210d4142b`, `8e78d80d`, ideal |
| `mc1000.ic12` | MC-1000 ROM, &E000 | **required** | no | `MC-1000 ROM, &E000`, 8192, `fd766f5ea4481ef7fd4df92cf7d8397cc2b5a6c4`, `750c95f0`, ideal |

## Bit Corporation Bit 90 (`bit90`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `bit90.u4` | Bit 90 U4 (start-up and ColecoVision routines) | **required** | no | `Bit 90 U4 (start-up and ColecoVision routines)`, 8192, `43328257136aff5a4984cceafdb5601200ac24b4`, `d00c7137`, ideal |
| `bit90.u3` | Bit 90 U3 (BASIC 3.1, first part) | **required** | no | `Bit 90 U3 (BASIC 3.1, first part)`, 8192, `78bc7f0fe4f5eb114773d654c92598512481abec`, `f6401dd8`, ideal |
| `bit90.u2` | Bit 90 U2 (BASIC 3.1, second part) | **required** | no | `Bit 90 U2 (BASIC 3.1, second part)`, 8192, `6644c217860aa9940bef7c6aeb50768810d9035b`, `66fc66b0`, ideal |
| `bit90.30_u4` | Bit 90 U4, version 3.0 | optional | no | `Bit 90 U4, version 3.0`, 8192, `6d296b09b661babd4c2ef6993f8e768a67932388`, `06d21fc2`, ideal |
| `bit90.30_u3` | Bit 90 U3 (BASIC 3.0, first part) | optional | no | `Bit 90 U3 (BASIC 3.0, first part)`, 8192, `25cac13627c0916d3ed2b92f0b2218b405de5be4`, `61fdccbb`, ideal |
| `bit90.30_u2` | Bit 90 U2 (BASIC 3.0, second part) | optional | no | `Bit 90 U2 (BASIC 3.0, second part)`, 8192, `c7dd96a1944fac40cbae20630f303a69de7e6313`, `b992b940`, ideal |

## Aquarius+ (`aquariusplus`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `aquariusplus.fpgarom` | Aquarius+ boot ROM | **required** | yes | `FPGA core 1.0`, 256, `826b996068eece36d70373d14d12e15a6d30c26d`, `e3c182a0`, ideal |
| `aquariusplus.romfs` | Aquarius+ system files (romfs.bin) | **required** | no | `V1.8, plusBASIC 0.71`, 241101, `47a8616f72dab50d892b54e77a7010a5c4f6b2b8`, `7db9d8dc`, ideal |

## Poisk (`poisk`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `poisk.bios-1991` | Poisk: ROM of 1991 | **required** | no | `Poisk: ROM of 1991`, 8192, `de202e1f7422d585a1385a002a4fcf9d756236e5`, `d61c56fd`, ideal |
| `poisk.bios-1991-2` | Poisk: ROM of 1991, second | optional | no | `Poisk: ROM of 1991, second`, 8192, `3e477962be3cea09662cb2e3ad9966ad01c7455d`, `84430b4f`, ideal |
| `poisk.disk-3.02` | Poisk: disk card ROM 3.02 (Moscow, 1991) | **required** | no | `Poisk: disk card ROM 3.02 (Moscow, 1991)`, 2048, `50876fe4f5f4f32a242faa70f9154574cd315ec4`, `630010b1`, ideal |
| `poisk.disk-b504` | Poisk: disk card ROM, the maker's (B504) | optional | no | `Poisk: disk card ROM, the maker's (B504)`, 2048, `95117c40fd9f624fee08ccf37f615b16ff249688`, `967e172a`, ideal |
| `poisk.disk-3.04` | Poisk: disk card ROM 3.04 (V. Rusakov, 1992) | optional | no | `Poisk: disk card ROM 3.04 (V. Rusakov, 1992)`, 2048, `9fe7e0ab2242e50394d1162cf1a619b6f2994bfb`, `0b7f867d`, ideal |
| `poisk.test-ram` | Poisk: memory test cartridge | optional | no | `Poisk: memory test cartridge`, 8192, `ce2554eae8f0d2b6d482890dd198cf7e2d29c655`, `e42f5a61`, ideal |
| `poisk.test-io` | Poisk: input and output test cartridge | optional | no | `Poisk: input and output test cartridge`, 8192, `7267970ee27e3ea1d972bee8e74b17bac1051619`, `18a781de`, ideal |
| `poisk.test-board` | Poisk: main board test cartridge | optional | no | `Poisk: main board test cartridge`, 8192, `f2d1a6c90e4708bcc56186b2fb906fa852667084`, `c8210ffb`, ideal |
| `poisk.ms1502-5.2` | MS 1502: ROM 5.2 (22 March 1991) | optional | no | `MS 1502: ROM 5.2 (22 March 1991)`, 16384, `8a4d556473b5e0e59b05fab77c79c29f4d562412`, `0e65491e`, ideal |
| `poisk.ms1502-characters` | MS 1502: characters | optional | no | `MS 1502: characters`, 8192, `6766d275467672436e91ac2997ac6b77700eba1e`, `b2747a52`, ideal |
| `poisk.ms1502-basic` | MS 1502: BASIC cartridge | optional | no | `MS 1502: BASIC cartridge`, 32768, `003f872e12f00800e22ab6bbc009d36bfde67b9d`, `173d69fa`, ideal |
| `poisk.ms1502-5.0` | MS 1502: ROM 5.0 (5 October 1989) | optional | no | `MS 1502: ROM 5.0 (5 October 1989)`, 16384, `16a304e8de69ec4d8b92acda6bf28454c361a24f`, `9e97c6a0`, ideal |
| `poisk.ms1502-5.21` | MS 1502: ROM 5.21 (12 October 1992) | optional | no | `MS 1502: ROM 5.21 (12 October 1992)`, 16384, `04b0b09e0b86d9648a83352cc1590eb8963833e0`, `28c8f653`, ideal |
| `poisk.ms1502-5.31` | MS 1502: ROM 5.31 (12 October 1992) | optional | no | `MS 1502: ROM 5.31 (12 October 1992)`, 16384, `6f38977c22f9cc6c2bc6f6e53edc4048ca6b6721`, `a48295d5`, ideal |
| `poisk.ms1502-5.33-low` | MS 1502: ROM 5.33 (1 August 1993), first half | optional | no | `MS 1502: ROM 5.33 (1 August 1993), first half`, 8192, `81da44eec2e52cf04b1fc7053502270f51270590`, `9a55bc4f`, ideal |
| `poisk.ms1502-5.33-high` | MS 1502: ROM 5.33 (1 August 1993), second half | optional | no | `MS 1502: ROM 5.33 (1 August 1993), second half`, 8192, `d6f6d7cc2183abc77fbd9cd59132de5766f7c458`, `8dec077a`, ideal |

## MBC-550 (`mbc55x`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mbc55x.rom-1.20` | Sanyo MBC-550: ROM 1.20 | **required** | no | `ROM 1.20`, 8192, `6e8df0f3868e3fd0229a5c2720d6c01e46815cab`, `b439b4b8`, ideal |

## DEC Rainbow (`rainbow`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rainbow.23-022e5` | DEC Rainbow 100-B: ROM at F0000 (23-022E5) | **required** | no | `DEC Rainbow 100-B: ROM at F0000 (23-022E5)`, 16384, `736306d2a36bd44f95a39b36ebbab211cc8fea6e`, `9d1332b4`, ideal |
| `rainbow.23-020e5` | DEC Rainbow 100-B: ROM at F8000 (23-020E5) | **required** | no | `DEC Rainbow 100-B: ROM at F8000 (23-020E5)`, 16384, `8269b0d95dc6efbe67d500dac3999df4838625d8`, `8638712f`, ideal |
| `rainbow.23-037e3` | DEC Rainbow 100-B and 190: characters (23-037E3) | **required** | no | `DEC Rainbow 100-B and 190: characters (23-037E3)`, 4096, `bc299ff1cb74afcededf1a7beb9001188fdcf02f`, `1685e452`, ideal |
| `rainbow.23-176e4` | DEC Rainbow 100-A: ROM at FA000 (23-176E4) | optional | no | `DEC Rainbow 100-A: ROM at FA000 (23-176E4)`, 8192, `86604dccea84b46e05d705abeda25b12f7cc8c59`, `405e9619`, ideal |
| `rainbow.23-177e4` | DEC Rainbow 100-A: ROM at FC000 (23-177E4) | optional | no | `DEC Rainbow 100-A: ROM at FC000 (23-177E4)`, 8192, `ed19944ae711e97d6bec34c885be04c4c3c95852`, `1ec72a66`, ideal |
| `rainbow.23-092e4` | DEC Rainbow 100-A: ROM at FE000 (23-092E4) | optional | no | `DEC Rainbow 100-A: ROM at FE000 (23-092E4)`, 8192, `e82cf69b811f1e376621277f81db28e299fe06f0`, `c269175a`, ideal |
| `rainbow.23-020e3` | DEC Rainbow 100-A: characters (23-020E3) | optional | no | `DEC Rainbow 100-A: characters (23-020E3)`, 4096, `8e940e32f39ec5c51cae0351ddd59ab06416d5c6`, `b5ee2824`, ideal |
| `rainbow.190-rom0` | DEC Rainbow 190: ROM at F0000 | optional | no | `DEC Rainbow 190: ROM at F0000`, 16384, `4aff5b1e031d3b5eafc568b23e68235270bb34de`, `fac191d2`, ideal |
| `rainbow.190-rom1` | DEC Rainbow 190: ROM at F8000 | optional | no | `DEC Rainbow 190: ROM at F8000`, 16384, `d29793f7014c57a4e7cb77bbf6e84f9113635ed2`, `5ce59632`, ideal |

## DREAM 6800 (`dream6800`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dream6800.chipos` | DREAM 6800: CHIPOS | **required** | no | `CHIPOS`, 1024, `60f26e57a058262b30befceceab4363a5d65d877`, `3f97ca2e`, ideal |
| `dream6800.dreamsoft2` | DREAM 6800: Dreamsoft 2 | optional | no | `Dreamsoft 2`, 2048, `f594f313a74d7135c9fdd0bcb0093fc5771a9b7d`, `ded5712f`, ideal |
| `dream6800.dreamsoft2m` | DREAM 6800: Dreamsoft 2M | optional | no | `Dreamsoft 2M`, 2048, `f587ccbc0872f2982d61120d033f481a862b902b`, `eec8e56f`, ideal |

## SWTPC 6800 (`swtpc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `heathkit.h19_program` | Heathkit H19: terminal program | **required** | no | `Heath 444-46`, 4096, `fb4093d5b763be21a9580a0defebed664b1f7a7b`, `f4447da0`, ideal |
| `heathkit.h19_font` | Heathkit H19: characters | **required** | no | `Heath 444-29`, 2048, `130fb4ea8754106340c318592eec2d8a0deaf3d0`, `d595ac1d`, ideal |
| `heathkit.h19_keys` | Heathkit H19: keyboard | **required** | no | `Heath 444-37`, 2048, `df49ce64ae48652346a91648c58178a34fb37d3c`, `5c3e6972`, ideal |
| `swtpc.swtbug` | SWTPC 6800: SWTBUG monitor | **required** | no | `SWTBUG 1.00`, 1024, `089b2d2a56ce9526c3e78ce5d49ce368b9eabc0c`, `f9130ef4`, ideal |
| `swtpc.mikbug` | SWTPC 6800: MIKBUG monitor | optional | no | `MIKBUG 1.0`, 1024, `5ad585218f9c9c70f38b3c74e3ed5dfe0357621c`, `e7f4d9d0`, ideal |
| `swtpc.sbug` | SWTPC 6809: SBUG monitor | optional | no | `SBUG 1.8`, 2048, `de547b77653951c7424a069520d52c5b0432e98d`, `10a045a7`, ideal<br>`SBUG 1.9`, 2048, `da52ce76ac8b848d6c9580bd5ada4864eeb21e58`, `4a23c2d0`, ideal |

## Altair 680b (`altair680`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `heathkit.h19_program` | Heathkit H19: terminal program | **required** | no | `Heath 444-46`, 4096, `fb4093d5b763be21a9580a0defebed664b1f7a7b`, `f4447da0`, ideal |
| `heathkit.h19_font` | Heathkit H19: characters | **required** | no | `Heath 444-29`, 2048, `130fb4ea8754106340c318592eec2d8a0deaf3d0`, `d595ac1d`, ideal |
| `heathkit.h19_keys` | Heathkit H19: keyboard | **required** | no | `Heath 444-37`, 2048, `df49ce64ae48652346a91648c58178a34fb37d3c`, `5c3e6972`, ideal |
| `altair680.monitor` | Altair 680b: PROM monitor | **required** | no | `MITS 680b monitor`, 256, `257d3eb1343b8611dc05455aeed33615d581f29c`, `397e717f`, ideal |

## VTech Laser 500 (`laser500`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `27-0401-00-00.u6` | Laser 350/500/700 BASIC 3.0 | **required** | no | `Laser 350/500/700 BASIC 3.0`, 32768, `3210fddfab2f4c7855fa902fb8e2fc18d10d48f1`, `9bed01f7`, ideal |
| `27-393-00.u10` | Laser 350/500/700 characters | **required** | no | `Laser 350/500/700 characters`, 8192, `4650e8e339aad628c0e5d8a1944b21abff793446`, `d47313a2`, ideal |

## BGR Excalibur 64 (`excalibur64`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rom_1.ic17` | Excalibur 64 BASIC 1.1, first ROM | **required** | no | `Excalibur 64 BASIC 1.1, first ROM`, 16384, `e43ec7d040c2b2e548d22fd6bbc7df8b45a26e5a`, `e129a305`, ideal |
| `rom_2.ic24` | Excalibur 64 BASIC 1.1, second ROM | **required** | no | `Excalibur 64 BASIC 1.1, second ROM`, 8192, `91c527cce963481b7bebf077e955ca89578bb553`, `916d9f5a`, ideal |
| `genex_3.ic43` | Excalibur 64 characters | **required** | no | `Excalibur 64 characters`, 4096, `2ced636cb7b94ba9d329868d7ecf79963cefe9d9`, `b91619a9`, ideal |
| `hm7603.ic55` | Excalibur 64 colours | **required** | no | `Excalibur 64 colours`, 32, `331ff3c913846191ddd97cacb80bd19438c1ff71`, `c74f47dc`, ideal |

## Wren Executive (`wren`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `wren.u105` | Wren ROM, U105 | **required** | no | `Wren ROM, U105`, 8192, `3412cd8b3a03f68d564a2da04ec3fc7d68cb6b99`, `8b4e4fe4`, ideal |
| `wren.u120` | Wren ROM, U120 | **required** | no | `Wren ROM, U120`, 8192, `d979c33c1607fbf7048f46ef22e2030935f9eb59`, `dd7ed73e`, ideal |

## North Star Advantage (`advantage`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `advantage.rom_b` | Advantage boot PROM, revision B | **required** | no | `Advantage boot PROM, revision B`, 4096, `1acabc66709b236fb94951a40d20f55bed9adfdd`, `7d392ac8`, ideal |
| `advantage.rom_a` | Advantage boot PROM, revision A | optional | no | `Advantage boot PROM, revision A`, 4096, `4b7134b589d13c4de7081fc7da648a66613e1288`, `61c53b6e`, ideal |

## Epson HX-20 (`hx20`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `hx20.slave` | HX-20: the slave processor's ROM | optional | no | `the slave processor's ROM`, 4096, `c6b54163bb268e4f4f5c79aa2e83ec51f775b16a`, `b36f5b99`, ideal |
| `hx20.tf20` | HX-20: the TF-20 disk unit's ROM (tfx.15e) | optional | no | `the TF-20 disk unit's ROM (tfx.15e)`, 2048, `c9bdf393f757ba5d8f838108ceb2b079be1d616e`, `af34f084`, ideal |
| `hx20.v11.8000` | HX-20: ROM 1.1, &8000 (12E) | optional | no | `ROM 1.1, &8000 (12E)`, 8192, `f15c537824b7effde9d9b9a21e92a081fb089371`, `4de0b4b6`, ideal |
| `hx20.v11.a000` | HX-20: ROM 1.1, &A000 (13E) | optional | no | `ROM 1.1, &A000 (13E)`, 8192, `3163954ed9981f70f590ee98bcc8e19e4be6527a`, `10d6ae76`, ideal |
| `hx20.v11.c000` | HX-20: ROM 1.1, &C000 (14E) | optional | no | `ROM 1.1, &C000 (14E)`, 8192, `b282d7233b2689820fcf718dbe1e93d623b67e4f`, `26c203a1`, ideal |
| `hx20.v11.e000` | HX-20: ROM 1.1, &E000 (15E) | optional | no | `ROM 1.1, &E000 (15E)`, 8192, `e0b5cf107a9387e34a0e46f54328b89696c0bdc5`, `101cb3e8`, ideal |
| `hx20.v10.8000` | HX-20: ROM 1.0, &8000 (15E) | optional | no | `ROM 1.0, &8000 (15E)`, 8192, `292ace94b4dad267aa7786dc64e68ac6f3c98aa7`, `33fbb1ab`, ideal |
| `hx20.v10.a000` | HX-20: ROM 1.0, &A000 (14E) | optional | no | `ROM 1.0, &A000 (14E)`, 8192, `ebae367b0fa5f42ac78424df2534312296fd6fdc`, `27d743ed`, ideal |
| `hx20.v10.c000` | HX-20: ROM 1.0, &C000 (13E) | optional | no | `ROM 1.0, &C000 (13E)`, 8192, `3248a1ddf0d8df7e9f2fe96955385218d760c4ad`, `f5cc8868`, ideal |
| `hx20.v10.e000` | HX-20: ROM 1.0, &E000 (12E) | optional | no | `ROM 1.0, &E000 (12E)`, 8192, `8fba63037f2418aee9e933a353b052a5ed816ead`, `ed7482c6`, ideal |
| `hx20.v11e.e000` | HX-20: European ROM 1.1, &E000 (15E) | optional | no | `European ROM 1.1, &E000 (15E)`, 8192, `860c3579c45e96c5e6a877f4fbe77abacb0d674e`, `fd339aa5`, ideal |

## Sega AI Computer (`segaai`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `segaai.c0000` | Sega AI: ROM at C0000 | **required** | no | `mpr-7689.ic5`, 131072, `bf52d22b119d54410dad4949b0687bb0edf3e143`, `62402ac9`, ideal |
| `segaai.e0000` | Sega AI: ROM at E0000 | **required** | no | `e000_8_24.ic3`, 65536, `cbf8473d1e3d8037ea98e9ca8b9aafdc8d16ff23`, `c8b6a539`, ideal |
| `segaai.f0000` | Sega AI: ROM at F0000 | **required** | no | `f000_7_21.ic4`, 65536, `68c130048f16d6a0abe1978e84440931470222d9`, `64d6cd8c`, ideal |
| `segaai.speech1` | Sega AI: speech, first half | **required** | no | `mpr-7619.ic14`, 131072, `c8d5408bba65b17301f19cf9ebd2b635d642525a`, `d1aea002`, ideal |
| `segaai.speech2` | Sega AI: speech, second half | **required** | no | `mpr-7620.ic15`, 131072, `02aede7a3e2fda9cbca621b530afa4520cf16610`, `e042754b`, ideal |

## RM Nimbus (`nimbus`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `nimbus.bios125a.even` | RM Nimbus: BIOS 1.25a (December 1985), even bytes | optional | no | `RM Nimbus: BIOS 1.25a (December 1985), even bytes`, 32768, `32cc2485468c6a9944e505162e319a283eef8a84`, `15888320`, ideal |
| `nimbus.bios125a.odd` | RM Nimbus: BIOS 1.25a (December 1985), odd bytes | optional | no | `RM Nimbus: BIOS 1.25a (December 1985), odd bytes`, 32768, `12e1a7d22439d512b221c355d641d113f0e6568e`, `5870df28`, ideal |
| `nimbus.bios131a.even` | RM Nimbus: BIOS 1.31a (June 1986), even bytes | optional | no | `RM Nimbus: BIOS 1.31a (June 1986), even bytes`, 32768, `456bbe37afcd4429cca76ba2d6bd534dfda3fc9c`, `b224359d`, ideal |
| `nimbus.bios131a.odd` | RM Nimbus: BIOS 1.31a (June 1986), odd bytes | optional | no | `RM Nimbus: BIOS 1.31a (June 1986), odd bytes`, 32768, `1b640163a7efbc24381c7b24976a8609c066959b`, `6416eb05`, ideal |
| `nimbus.bios132c.even` | RM Nimbus: BIOS 1.32c (March 1987), even bytes | optional | no | `RM Nimbus: BIOS 1.32c (March 1987), even bytes`, 32768, `4348b293f5c443453c08663809bfa5c462222137`, `4876cc4f`, ideal |
| `nimbus.bios132c.odd` | RM Nimbus: BIOS 1.32c (March 1987), odd bytes | optional | no | `RM Nimbus: BIOS 1.32c (March 1987), odd bytes`, 32768, `1db5e3ff8bb237f006b53d5f91b080f99e95a58e`, `91b88b29`, ideal |
| `nimbus.bios132d.even` | RM Nimbus: BIOS 1.32d (January 1989), even bytes | optional | no | `RM Nimbus: BIOS 1.32d (January 1989), even bytes`, 32768, `29309cb8bfe9256d4684f3e6575e3720b0dcacd4`, `8ef4a357`, ideal |
| `nimbus.bios132d.odd` | RM Nimbus: BIOS 1.32d (January 1989), odd bytes | optional | no | `RM Nimbus: BIOS 1.32d (January 1989), odd bytes`, 32768, `b5cb16df23bd30af5556660364e4733790f99164`, `e0ecbc02`, ideal |
| `nimbus.bios132f.even` | RM Nimbus: BIOS 1.32f (November 1989), even bytes | **required** | no | `RM Nimbus: BIOS 1.32f (November 1989), even bytes`, 32768, `af806405ec6fbc20385705f90d5059a47de17b08`, `0be3db64`, ideal |
| `nimbus.bios132f.odd` | RM Nimbus: BIOS 1.32f (November 1989), odd bytes | **required** | no | `RM Nimbus: BIOS 1.32f (November 1989), odd bytes`, 32768, `da7f828f7f96087518bea1a3d89fee59b283b4ba`, `786c31e8`, ideal |
| `nimbus.bios140d.even` | RM Nimbus: BIOS 1.40d (February 1990), even bytes | optional | no | `RM Nimbus: BIOS 1.40d (February 1990), even bytes`, 32768, `3baa369a0e7ef138ca29aae0ee8a89ab670a02b9`, `b0826b0b`, ideal |
| `nimbus.bios140d.odd` | RM Nimbus: BIOS 1.40d (February 1990), odd bytes | optional | no | `RM Nimbus: BIOS 1.40d (February 1990), odd bytes`, 32768, `82e0dcdc6c7a83339af68d6cb61211fcb14bed88`, `b8d3dc0b`, ideal |
| `nimbus.controller` | RM Nimbus: peripheral controller (8031) | **required** | no | `RM Nimbus: peripheral controller 1.02u`, 4096, `0f11e0b7386c6368d20e1fc7a6196d670f924825`, `75c6adfd`, ideal |
| `nimbus.settings` | RM Nimbus: settings memory as delivered | optional | no | `RM Nimbus: settings memory`, 32, `0b6607f008dd92d6ab9af62b0b042fc3f5f4461c`, `1a39de76`, ideal |

## Mindset (`mindset`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mindset.bios.even` | Mindset: BIOS 1.7, even bytes | **required** | no | `Mindset: BIOS 1.7, even bytes`, 16384, `676f30f170c14174dbff3b5cbf98d0f23472b7c4`, `00474dc1`, ideal |
| `mindset.bios.odd` | Mindset: BIOS 1.7, odd bytes | **required** | no | `Mindset: BIOS 1.7, odd bytes`, 16384, `39105eacdd7ddc13e449e2c32743e828bef33595`, `1434af10`, ideal |
| `mindset.system` | Mindset: system controller (8042) | **required** | no | `Mindset: system controller (8042)`, 2048, `2f0bf5b134dc703cbc72e0c6df5b7beda1b39e70`, `69da82c9`, ideal |
| `mindset.sound` | Mindset: sound controller (8042) | **required** | no | `Mindset: sound controller (8042)`, 2048, `30cdc0dedaa5246f4952df452a99ca22e3cd0636`, `7bea5edd`, ideal |
| `mindset.keyboard` | Mindset: keyboard controller (8749), 3.0 | **required** | no | `Mindset: keyboard controller (8749), 3.0`, 2048, `1d01dbda4730f26125ba2564a608c2f8ddfc05b3`, `1c6aa433`, ideal |

## Compis (`compis`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `compis.rom20.ic40` | Compis: ROM 2.0, IC40 | optional | no | `Compis: ROM 2.0, IC40`, 16384, `eaf8ae897e1a4b62d3038ff23777ce8741b766ef`, `195ef6bf`, ideal |
| `compis.rom20.ic36` | Compis: ROM 2.0, IC36 | optional | no | `Compis: ROM 2.0, IC36`, 16384, `8ba33d206351c52f44f1aa76cc4d7f292dcef761`, `7c918f56`, ideal |
| `compis.rom20.ic39` | Compis: ROM 2.0, IC39 | optional | no | `Compis: ROM 2.0, IC39`, 16384, `cac36c9caa2f5bb42d7a6d5b84f419318628935f`, `3cca66db`, ideal |
| `compis.rom20.ic35` | Compis: ROM 2.0, IC35 | optional | no | `Compis: ROM 2.0, IC35`, 16384, `f32e43604107def2c2259898926d090f2ed62104`, `43c38e76`, ideal |
| `compis.rom302.ic39` | Compis: ROM 3.02, IC39 | optional | no | `Compis: ROM 3.02, IC39`, 32768, `4cbd4ba6c6c915c04dfc913ec49f87c1dd7344e3`, `16a7651e`, ideal |
| `compis.rom302.ic35` | Compis: ROM 3.02, IC35 | optional | no | `Compis: ROM 3.02, IC35`, 32768, `572e45030de552bb1949a7facbc885b8bf033fc6`, `ae546bef`, ideal |
| `compis.rom303.ic39` | Compis: ROM 3.03, IC39 | **required** | no | `Compis: ROM 3.03, IC39`, 32768, `44ea20ef4008849af036c1a945bc4f27431048fb`, `e7302bff`, ideal |
| `compis.rom303.ic35` | Compis: ROM 3.03, IC35 | **required** | no | `Compis: ROM 3.03, IC35`, 32768, `eb6b2e3cb0f42fd5ffdf44f70e652ecb9714ce30`, `b0694026`, ideal |
| `compis.keyboard` | Compis: keyboard processor (8748) | **required** | no | `Compis: keyboard processor, 1.3`, 2048, `c04e2d325b9c04818bc7c47c3bf32b13862b11ec`, `3f87d138`, ideal |

## :YES (`yes`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `yes.rom.even` | Philips :YES: ROM, even bytes (23494) | **required** | no | `Philips :YES: ROM, even bytes (23494)`, 32768, `63af83c4055395a086c014f66dabbac1a728fb14`, `6d58b50f`, ideal |
| `yes.rom.odd` | Philips :YES: ROM, odd bytes (23484) | **required** | no | `Philips :YES: ROM, odd bytes (23484)`, 32768, `f888f3c291c405f6cb873b5f8ba00eb638947cbb`, `3530cce3`, ideal |
| `yes.characters` | Philips :YES: characters (23502) | **required** | no | `Philips :YES: characters (23502)`, 8192, `87c3a6cb7fbe982f88abb85426785228c2b33bb7`, `e3324683`, ideal |

## National JR-100 (`jr100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `jr100.rom` | National JR-100 ROM | **required** | no | `BASIC 1.0`, 8192, `edae3daaa94924e444bbe485ac2bcd5cb5b22ca2`, `951d08a1`, ideal |
| `jr100.export` | Panasonic JR-100U ROM | optional | no | `BASIC 1.1`, 8192, `78a51f2ae055bf4dc1b0887a6277f5dbbd8ba512`, `f589dd8d`, ideal |

## National JR-200 (`jr200`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `jr200.basic` | National JR-200 BASIC | **required** | no | `National JR-200 BASIC`, 8192, `551823e7ca63f459eb46eb4c7a3e1e169fba2ca2`, `bfed707b`, ideal |
| `jr200.system` | National JR-200 system ROM | **required** | no | `National JR-200 system ROM`, 8192, `5da98d4ce9cba8096d98e6f2de60baa1673406d0`, `a1cb5027`, ideal |
| `jr200.characters` | National JR-200 characters | **required** | no | `National JR-200 characters`, 2048, `6fe890757ebc65bbde67227f9c7c490d8edd84f2`, `cb641624`, ideal |
| `jr200.export_basic` | Panasonic JR-200U BASIC | optional | no | `Panasonic JR-200U BASIC`, 8192, `910927b98a8338ba072173d79613422a8cb796da`, `cc53eb52`, ideal |
| `jr200.export_system` | Panasonic JR-200U system ROM | optional | no | `Panasonic JR-200U system ROM`, 8192, `17d3fdedb4de521da7b10417407fa2b61f01a77a`, `37ca3080`, ideal |

## Hitachi Basic Master (`basicmaster`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `basicmaster.basic` | Basic Master Jr BASIC | **required** | no | `Basic Master Jr BASIC`, 12288, `cdb3535663090f5bcaba20b1dbf1f34724ef6a5f`, `2318e04e`, ideal |
| `basicmaster.printer` | Basic Master Jr printer ROM | **required** | no | `Basic Master Jr printer ROM`, 2048, `b8dd5348790d76961b6bdef41cfea371fdbcd93d`, `b9aea867`, ideal |
| `basicmaster.monitor` | Basic Master Jr monitor | **required** | no | `Basic Master Jr monitor`, 4096, `be747bc40fdca66b040e0f792b05fcd43a1565ce`, `776cfa3a`, ideal |
| `basicmaster.font` | Basic Master Jr characters | **required** | no | `Basic Master Jr characters`, 2048, `d7c7dd57d6fc3b3d44f14c32182717a48e24587f`, `258c6fd7`, ideal |

## Hitachi Basic Master Level 3 (`bml3`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `bml3.basic1` | Basic Master Level 3 BASIC, first part | **required** | no | `Basic Master Level 3 BASIC, first part`, 8192, `047948fac6808717c60a1d0ac9205a5725362430`, `954b9bad`, ideal |
| `bml3.basic2` | Basic Master Level 3 BASIC, second part | **required** | no | `Basic Master Level 3 BASIC, second part`, 8192, `94cb616df4caa6415c5076f9acdf675acb7453e2`, `b27a48f5`, ideal |
| `bml3.basic3` | Basic Master Level 3 BASIC, third part | **required** | no | `Basic Master Level 3 BASIC, third part`, 8192, `edc732f1cd421e0cf45ffcfc71c5589958ceaae7`, `fe3988a5`, ideal |
| `bml3.font` | Basic Master Level 3 characters | **required** | no | `Basic Master Level 3 characters`, 4096, `dc411b447ca414e94843636d8b5f910c954581fb`, `0b6f2f10`, ideal |
| `bml3.mp1802` | MP-1802 disk interface | optional | no | `MP-1802 disk interface`, 2048, `92f7d1cebecafa7472e45c4999520de5c01c6dbc`, `8d0dc101`, ideal |
| `bml3.kanji` | MP-9740 kanji ROM | optional | no | `MP-9740 kanji ROM`, 131072, `65fead5d0d779b242f6e0ac25fcc9899dc343101`, `de99a726`, ideal |
| `bml3.s1_basic` | Hitachi S1 BASIC | optional | no | `Hitachi S1 BASIC`, 32768, `81c926f9fa658012cd04b30176aad800db46594e`, `efb80721`, ideal |
| `bml3.s1_system` | Hitachi S1 system ROM | optional | no | `Hitachi S1 system ROM`, 32256, `18af24fa8f123960562fbe1c58e209d06d62c205`, `e266108c`, ideal |
| `bml3.s1_vectors` | Hitachi S1 vectors | optional | no | `Hitachi S1 vectors`, 16, `7e52264e0fdb5cb9a3489c70842f4d12146060ba`, `81cc0e4d`, ideal |
| `bml3.s1_font` | Hitachi S1 characters | optional | no | `Hitachi S1 characters`, 4096, `a3abbdea9f6656bd795fd35ee806a54d7be35de0`, `d1f27c5a`, ideal |

## COSMAC VIP (`vip`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vip.rom` | COSMAC VIP operating system | **required** | no | `COSMAC VIP operating system`, 512, `20c9bf689766c09611547db4b3c7a6911c3eb381`, `334f5527`, ideal |
| `chip8` | CHIP-8 interpreter, for .ch8 programs | optional | no | `RCA CHIP-8 interpreter`, 512, `8aa634c239004ff041c9adbf9144bd315ab5fc77`, `438ec5d5`, ideal |
| `chip8x` | CHIP-8X interpreter, for .c8x programs | optional | no | `RCA CHIP-8X interpreter`, 768, `91f126c0bedea2aa5760b15f4dc67f3eeb384f89`, `913b7961`, ideal<br>`RCA CHIP-8X interpreter (MAME's dump)`, 768, `ed438747b577399f6ccbf20fe14156f768842898`, `79c5f6f8`, ideal |
| `vp700.rom` | VP-700 Tiny BASIC | optional | no | `VP-700 Tiny BASIC`, 4096, `8fa88740cae82d8d62ea34891a657d3ca1fb732a`, `3f2b8524`, ideal |

## ELF II (`elf2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `giantboard` | Giant Board monitor, as Intel HEX | **required** | no | `Giant Board monitor`, 733, `6f6e2bb58a84493a34b3f2e8a9d10859c0c10123`, `37119fca`, ideal |
| `elf_chip8` | CHIP-8 interpreter for the ELF II, for .ch8 programs | optional | no | `ELF II CHIP-8 interpreter`, 1728, `4e1f5b6068e8fe2dba4270b756dba5e3627ad84f`, `f15532f7`, ideal |
| `elf_full_basic` | Full BASIC, for the Full BASIC and Math board | optional | no | `Netronics Full BASIC`, 6144, `ae25417dafc32cc5720e35e5e8a6c26b9fd09e76`, `26436ccb`, ideal |

## Telmac (`telmac`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `telmac.rom` | Telmac 1800 and 2000 monitor | **required** | no | `Telmac 2000 monitor`, 512, `008da3ef4f69ab1a493362dfca856375b19c94bd`, `79da3221`, ideal |
| `nano.rom` | Oscom Nano monitor | optional | no | `Oscom Nano monitor`, 512, `ac41f5e38bcd4b80bd7a5b277a2c600899fd5fb8`, `1ec1b432`, ideal |
| `chip8` | CHIP-8 interpreter, for .ch8 programs | optional | no | `RCA CHIP-8 interpreter`, 512, `8aa634c239004ff041c9adbf9144bd315ab5fc77`, `438ec5d5`, ideal |

## COMX-35 (`comx35`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `comx35-1.01.rom` | COMX-35 BASIC V1.01 | **required** | no | `COMX BASIC V1.01`, 16384, `799646810510d8236fbfafaff7a73d5170990f16`, `609d89cd`, ideal |
| `comx35-1.00.rom` | COMX-35 BASIC V1.00 | optional | no | `COMX BASIC V1.00`, 16384, `062328361629019ceed9375afac18e2b7849ce47`, `68d0db2d`, ideal |
| `comx35-box.rom` | Expansion box | optional | no | `COMX expansion box`, 4096, `3f9a3d9940b36d4fee5eca9f1359c99d7ed545b9`, `52cb44e2`, ideal |
| `comx35-dos.rom` | Floppy disk card, DOS V1.2 | optional | no | `COMX DOS V1.2`, 8192, `290e19bdc89e3c8059e63d5ae3cca4daa194e1fe`, `cf4ecd2e`, ideal |

## Pecom 32 and 64 (`pecom`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pecom64-4.rom` | Pecom 64, version 4 | **required** | no | `Pecom 64 ROM version 4`, 32768, `6746449531bbd9e2301041e644c702779a91dab4`, `663ace19`, ideal |
| `pecom64-1.rom` | Pecom 64, version 1 | optional | no | `Pecom 64 ROM version 1`, 32768, `2738a02c69cc390a00bd38f767534de9c74db34d`, `8c02ff75`, ideal |
| `pecom32.rom` | Pecom 32 | optional | no | `Pecom 32 ROM`, 16384, `de69f22568161ced801973345fa39d6d207b9e8c`, `b3b1ea23`, ideal |

## Telmac TMC-600 (`tmc600`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tmc600.rom` | TMC-600 BASIC | **required** | no | `TMC-600 BASIC, version 3 (SB30 to SB33)`, 16384, `4e8ee752c062f3e8f71e07ce652a52e7b12f3f11`, `7eef1e6e`, ideal |
| `tmc600-extension.rom` | TMC-600 BASIC extension | **required** | no | `TMC-600 extension 151182`, 4096, `4552e1f06d0e338ba7b0f1c3a20b8a51c27dafde`, `c1a8d9d8`, ideal |
| `tmc600-characters.rom` | TMC-600 characters | **required** | no | `TMC-600 character ROM`, 4096, `371156fb38fa5319c6fde537ccf14eed94e7adfb`, `93f92cbf`, ideal |

## Sanyo PHC-25 (`phc25`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `phc25.rom0` | PHC-25 BASIC, Europe, part 1 | **required** | no | `PHC-25 BASIC, Europe, part 1`, 8192, `582376bee455e124de24ba4ac02326c8a592fa5a`, `fa28336b`, ideal |
| `phc25.rom1` | PHC-25 BASIC, Europe, part 2 | **required** | no | `PHC-25 BASIC, Europe, part 2`, 8192, `dc3db78c0cdc89f1605200d39535be65a4091705`, `38fd578b`, ideal |
| `phc25.rom2` | PHC-25 BASIC, Europe, part 3 | **required** | no | `PHC-25 BASIC, Europe, part 3`, 8192, `1587827fe9438780b50164727ce3fdea1b98078a`, `54392b27`, ideal |
| `phc25.font` | PHC-25 characters, Europe | **required** | no | `PHC-25 characters, Europe`, 4096, `6fc388c17fb43debfbc1464f767d0ce1375ce27b`, `e56fb8c5`, ideal |
| `phc25.j_rom0` | PHC-25 BASIC, Japan, part 1 | optional | no | `PHC-25 BASIC, Japan, part 1`, 8192, `9fe960a8245f28efc04defeeeaceb1e5ec6793b8`, `287e83b0`, ideal |
| `phc25.j_rom1` | PHC-25 BASIC, Japan, part 2 | optional | no | `PHC-25 BASIC, Japan, part 2`, 8192, `5d44b883b6264cb5d2e21b2269308630c62e0e56`, `6223f945`, ideal |
| `phc25.j_rom2` | PHC-25 BASIC, Japan, part 3 | optional | no | `PHC-25 BASIC, Japan, part 3`, 8192, `6121e85947921e434d0157c378de3d81537f6b9f`, `da859ae4`, ideal |
| `phc25.j_font` | PHC-25 characters, Japan | optional | no | `PHC-25 characters, Japan`, 4096, `88b5095a5d3f09f9f508c8779c02823a887b7ba6`, `ddb24f2b`, ideal |

## Bandai RX-78 GUNDAM (`rx78`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rx78.rom` | RX-78 monitor | **required** | no | `RX-78 monitor`, 8192, `ba39e73e6eb7cbb8906fff1f81a98964cd62af0d`, `a194ea53`, ideal |
| `rx78.basic` | BS-BASIC V1.0 cartridge | optional | no | `BS-BASIC V1.0 cartridge`, 16384, `6ebbff7eb718822cad3c1216882df5d9f2d3a03f`, `e52b383f`, ideal |

## Sony SMC-777 and SMC-777C (`smc777`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `smc777.rom` | SMC-777 ROM | **required** | no | `SMC-777 ROM`, 16384, `3c24b742c38bbaac85c0409652ba36e20f4687a1`, `b2520d31`, ideal<br>`SMC-777 ROM, second version`, 16384, `a7396f5c292f11639ffbf0b909e8473c5aa63518`, `c1494b8f`, ideal |
| `smc777-kanji.rom` | SMC-777 kanji ROM (MAME marks it a bad dump) | optional | no | `kanjirom.dat`, 144384, `65175c8357bcfc043d312d19cf84ec4cae7369dc`, bad |

## Casio FP-1100 (`fp1100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `fp1100-basic.rom` | FP-1100 BASIC | **required** | no | `C82-BASIC 1.1`, 36864, `985757b9c62abd17b0bd77db751d7782f2710ec3`, `7c7dd17c`, ideal |
| `fp1100-sub1.rom` | FP-1100 ROM inside the uPD7801G-101 | **required** | no | `uPD7801G-101`, 4096, `917d5b398b9e7b9a6bfa5e2f88c5b99923c3c2a3`, `8feda489`, ideal |
| `fp1100-sub2.rom` | FP-1100 second processor's ROM | **required** | no | `FP-1100`, 4096, `0188d5a7b859075cb156ee55318611bd004128d7`, `359f007e`, ideal |
| `fp1100-sub3.rom` | FP-1100 characters | **required** | no | `FP-1100`, 3968, `a9ae6b03e06ea2f5db30dfd51ebf5aede01d9672`, `fb2b577a`, ideal |
| `fp1000-sub2.rom` | FP-1000 second processor's ROM | optional | no | `FP-1000, chip E21`, 4096, `37fb9308505b47db36f8c341144ca3fe3fec64af`, `67a668a9`, ideal |
| `fp1000-sub3.rom` | FP-1000 characters | optional | no | `FP-1000, chip E8`, 4096, `b3cc5484426c19a7266d17ea5c4d55441b4e3be8`, `2aefa4e4`, ideal |

## Mitsubishi MULTI 8 (`multi8`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `multi8-basic.rom` | MULTI 8 BASIC | **required** | no | `M-BASIC 80 1.0`, 32768, `0f5a565ecfbf79237badbf9011dcb374abe74a57`, `2131a3a8`, ideal |
| `multi8-font.rom` | MULTI 8 characters (MAME marks it a bad dump) | **required** | no | `font.rom`, 2048, `57480510fb30af1372df5a44b23066ca61c6f0d9`, bad |
| `multi8-kanji.rom` | MULTI 8 kanji ROM (MAME marks it a bad dump) | optional | no | `kanji.rom`, 131072, `7173cc5053a281d73cfecfacd31442e21ee7474a`, bad |

## IQ 151 (`iq151`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `iq151.standard` | IQ 151 monitor: Standard | **required** | no | `IQ 151 monitor: Standard`, 4096, `4d75c73f155ed4dc2ac51a9c22232f869cca95e2`, `acd10268`, ideal |
| `iq151.disassembler` | IQ 151 monitor: With a disassembler | optional | no | `IQ 151 monitor: With a disassembler`, 4096, `703e3271a124c3ef9330ae399308afd903316ab9`, `45c2174e`, ideal |
| `iq151.cpm` | IQ 151 monitor: CP/M, 25 September 1987 | optional | no | `IQ 151 monitor: CP/M, 25 September 1987`, 4096, `4df396edc375dd2dd3c82c4d2affb4f5451066f1`, `26f57013`, ideal |
| `iq151.cpm-1988` | IQ 151 monitor: CP/M, 3 January 1988 (Komenium) | optional | no | `IQ 151 monitor: CP/M, 3 January 1988 (Komenium)`, 4096, `ae4f3b1ba2511a1f91c4e8afdfc0e5aeb0fb3a42`, `6743e1b7`, ideal |
| `iq151.cpm-1988b` | IQ 151 monitor: CP/M, 22 October 1988 | optional | no | `IQ 151 monitor: CP/M, 22 October 1988`, 4096, `aeede77f42999df112f06b63841304c40a1ca278`, `e694d7af`, ideal |
| `iq151.cpm-variel` | IQ 151 monitor: CP/M, Variel | optional | no | `IQ 151 monitor: CP/M, Variel`, 4096, `1c4d260b50969bdad7ea9f660129e895900e32b3`, `65c04ab3`, ideal |
| `iq151.video32` | IQ 151 VIDEO 32 characters | **required** | no | `IQ 151 VIDEO 32 characters`, 1024, `18800543daf4daed3f048193c6ae923b4b0e87db`, `395567a7`, ideal |
| `iq151.video64` | IQ 151 VIDEO 64 characters | optional | no | `IQ 151 VIDEO 64 characters`, 2048, `4b2c1d41838d569228f61568c1a16a8d68b3dadf`, `cb6f43c0`, ideal |
| `iq151.basic6` | IQ 151 BASIC 6 | **required** | no | `IQ 151 BASIC 6`, 8192, `2fa3b142938ed5e8ec7c62a0a14a55cbde231a2e`, `8d9fd36f`, ideal |
| `iq151.basicg` | IQ 151 BASIC G | optional | no | `IQ 151 BASIC G`, 8192, `062a6812b167a8a94ee391a3e73a024b3fab3506`, `ac632b85`, ideal |
| `iq151.basicg-graphics` | IQ 151 BASIC G, the graphics | optional | no | `IQ 151 BASIC G, the graphics`, 4096, `0b04458518b3bc23d6af52a373f9f88aa5eb28a6`, `1890de5e`, ideal |
| `iq151.amos-pascal` | IQ 151 AMOS, the system and Pascal | optional | no | `IQ 151 AMOS, the system and Pascal`, 16384, `1da85d3382e3313a79b3e1384d60db48ea350d52`, `e6409320`, ideal |
| `iq151.amos-pascal1` | IQ 151 AMOS, Pascal's compiler | optional | no | `IQ 151 AMOS, Pascal's compiler`, 16384, `333340f3e5c20eecd9eb5dcea03b02372e61eeec`, `f6709004`, ideal |
| `iq151.amos-assembler` | IQ 151 AMOS, the assembler | optional | no | `IQ 151 AMOS, the assembler`, 16384, `c531d3d857eea7384ef69c24ce91f576feafa8b0`, `fea64786`, ideal |
| `iq151.disc2` | IQ 151 DISC 2 | optional | no | `IQ 151 DISC 2`, 2048, `3e2ca80934177e7a32d0905f5a0ad14072f9dabf`, `b189b170`, ideal |

## Tesla Ondra SPO 186 (`ondra`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ondra.tesla_a` | Ondra ROM A: Tesla, version 5 (MIKOS) | optional | no | `Ondra ROM A: Tesla, version 5 (MIKOS)`, 2048, `7feb4071d5142e4c2f891747b75fa4d48ccad262`, `6d56b815`, ideal |
| `ondra.tesla_b` | Ondra ROM B: Tesla, version 5 (MIKOS) | optional | no | `Ondra ROM B: Tesla, version 5 (MIKOS)`, 2048, `c1eac68b13fedc4d0d6f98b15e2a5397f0139dc3`, `5f145eaa`, ideal |
| `ondra.basic_a` | Ondra ROM A: Tesla, version 5 with BASIC | optional | no | `Ondra ROM A: Tesla, version 5 with BASIC`, 8192, `bce84ffb76041dcb831d4dbc7d287899aee89b99`, `665a59b6`, ideal |
| `ondra.basic_b` | Ondra ROM B: Tesla, version 5 with BASIC | optional | no | `Ondra ROM B: Tesla, version 5 with BASIC`, 8192, `4103e3d29462948943a79ae43752db79073327e8`, `dd5c7a8e`, ideal |
| `ondra.vili_a` | Ondra ROM A: ViLi 2.5 | **required** | no | `Ondra ROM A: ViLi 2.5`, 2048, `1f3700f670f158e4bed256aed751e2c1331a28e8`, `76932657`, ideal |
| `ondra.vili_b` | Ondra ROM B: ViLi 2.5 | **required** | no | `Ondra ROM B: ViLi 2.5`, 2048, `66f198e63f473e09350bcdbb10fe0cf440111bec`, `03a6073f`, ideal |
| `ondra.vili27_a` | Ondra ROM A: ViLi 2.7 | optional | no | `Ondra ROM A: ViLi 2.7`, 2048, `32a0d21bb29366f89f22ae4bd87dd6c827703389`, `3fa6f1ef`, ideal |
| `ondra.vili27_b` | Ondra ROM B: ViLi 2.7 | optional | no | `Ondra ROM B: ViLi 2.7`, 2048, `c3e6fb6b95a2bcbfc76770dd6753e3d2c71d54ac`, `8e8b127e`, ideal |
| `ondra.plus_a` | Ondra ROM A: Ondra+ (2021) | optional | no | `Ondra ROM A: Ondra+ (2021)`, 8192, `8ccde3f04c3457933815f66433a6d1c44662a76e`, `28123c5f`, ideal |
| `ondra.plus_b` | Ondra ROM B: Ondra+ (2021) | optional | no | `Ondra ROM B: Ondra+ (2021)`, 8192, `f7b0ecc4d3d859442f4e04702010d9871861a60c`, `2f58e3b0`, ideal |

## Juku (`juku`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `juku.3.43m-37` | Juku RomBios 3.43m, no. 37 (E5104) | **required** | no | `Juku RomBios 3.43m, no. 37 (E5104)`, 16384, `29366d74c0e27129f2484a973f7a6de659b90cf4`, `2c1c9cad`, ideal |
| `juku.2.43-32` | Juku RomBios 2.43, no. 32 (tape and disk) | optional | no | `Juku RomBios 2.43, no. 32 (tape and disk)`, 16384, `57311d53f6fe1e87e0755990f400253caccd4795`, `72c0da53`, ideal |
| `juku.3.3` | Juku Monitor 3.3, with BASIC | optional | no | `Juku Monitor 3.3, with BASIC`, 16384, `76407d99bf83035ef526d980c9468cb04972608c`, `ed22c287`, ideal |
| `juku.3.42-24` | Juku RomBios 3.42, no. 24 (for another keyboard) | optional | no | `Juku RomBios 3.42, no. 24 (for another keyboard)`, 16384, `a7185d747c94cd519868692ed3d10fade90dd6d5`, `6ce7ee3b`, ideal |
| `juku.3.43-31` | Juku RomBios 3.43, no. 31 | optional | no | `Juku RomBios 3.43, no. 31`, 16384, `73d62c032be1de06c0dd5618f4abccd4d0f3a329`, `761cfa16`, ideal |
| `juku.3.43m-35` | Juku RomBios 3.43m, no. 35 | optional | no | `Juku RomBios 3.43m, no. 35`, 16384, `7aa03497d88cfab9315aa3987765bc06ecb70013`, `85a017bc`, ideal |
| `juku.2.43m-43` | Juku RomBios 2.43m, no. 43 (for a PC's keyboard) | optional | no | `Juku RomBios 2.43m, no. 43 (for a PC's keyboard)`, 16384, `a7419bfd8249871cc7dbf5c6ea85022d6963fc9a`, `05678f9f`, ideal |
| `juku.jbasic` | Juku JBASIC 1.1 cartridge | **required** | no | `Juku JBASIC 1.1 cartridge`, 8192, `27e40395e8b49e2f9febf2b23773fbfe251befcf`, `078259dc`, ideal |

## Robotron A 5105 (`a5105`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `a5105.k1505_00` | A 5105 system ROM, &0000 | **required** | no | `A 5105 system ROM, &0000`, 32768, `5c33139db9f59e50da5c76729752f8e653ae34ae`, `0ed5f556`, ideal |
| `a5105.k1505_80` | A 5105 system ROM, &8000 | **required** | no | `A 5105 system ROM, &8000`, 8192, `7e5b587c59676e8549561117ea0b70234f439a94`, `350e4958`, ideal |
| `a5105.k5651_40` | K 5651 disk unit ROM, &4000 | **required** | no | `K 5651 disk unit ROM, &4000`, 8192, `9a7bbe6f0d180dd513c7854f441cee986c8d9765`, `f4ad4739`, ideal |
| `a5105.k5651_60` | K 5651 disk unit ROM, &6000 | **required** | no | `K 5651 disk unit ROM, &6000`, 8192, `7c16226be6c4c71013e8008fba9d2e9c5640b6a7`, `c77dde3f`, ideal |

## Apple 1 (`apple1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `apple1.a1` | Apple 1 monitor PROM A1 (low halves) | **required** | no | `apple-a1.a1`, 256, `9deee2d39903209b20c3fc6b58e16372f8efece1`, `434f8ce6`, ideal |
| `apple1.a2` | Apple 1 monitor PROM A2 (high halves) | **required** | no | `apple-a2.a2`, 256, `b6468b72295b7d8ac288d104d252f24de1f1d611`, `254bfb95`, ideal |
| `apple1.s2513` | Apple 1 character generator (Signetics 2513) | **required** | no | `s2513.d2`, 512, `b18aae0a2d4f92f5a7e22640719bbc4652f3f4ee`, `a7e567fc`, ideal |
| `apple1.a3` | Apple 1 cassette interface PROM A3 (high halves) | **required** | no | `apple-a3.3`, 256, `71906932727ef70952ef6afe6b08708df15cd67d`, `6eae8f52`, ideal |
| `apple1.a4` | Apple 1 cassette interface PROM A4 (low halves) | **required** | no | `apple-a4.4`, 256, `851f3bd6863859a1a6909179a5e5bf744b3d807e`, `94efa977`, ideal |
| `apple1.basic` | Apple 1 BASIC, as its cassette A1T001X leaves it at E000 | optional | no | `basic.bin`, 4096, `04269c1c66e7d5b4aa5035462c6e612bf2ae9b91`, `d5e86efc`, ideal |

## Apple III (`apple3`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `apple3.rom` | Apple III ROM | **required** | no | `apple3.rom`, 4096, `579ee4cd2b208d62915a0aa482ddc2744ff5e967`, `55e8eec9`, ideal<br>`apple3.rom`, 4096, `8043f914ebdcdab9838dbb78f8a2ee3867d210d2`, `1af7ec42`, ideal |
| `apple3.sequencer` | Disk II sequencer PROM (341-0028) | optional | no | `341-0028-a.rom`, 256, `e5c38009b679757b410809bc09a85008ab83212b`, `661a54d0`, ideal |

## Lisa (`lisa`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `lisa.boot_h_high` | Lisa boot ROM, revision H, high byte | **required** | no | `341-0175-h`, 8192, `97a89ce1218b8aa38f69f92f6f363f435c887914`, `adfd4516`, ideal |
| `lisa.boot_h_low` | Lisa boot ROM, revision H, low byte | **required** | no | `341-0176-h`, 8192, `2a81e4d483f50ae8a2519621daeb7feb440a3e4d`, `546d6603`, ideal |
| `lisa.cop` | Lisa I/O board's COP421 | **required** | no | `341-0064a.u9f`, 1024, `d46e67df75c9e3e773d20542fb9d5b1d2ac0fb9b`, `e6849910`, ideal |
| `lisa.keyboard` | Lisa keyboard's 8049 | **required** | no | `23-08048-423.bin`, 1024, `6a482a6d1d6b882f9930b16020b8090ff4dd946d`, `eb3f3837`, ideal |
| `lisa.video` | Lisa video PROM | **required** | no | `341-0229-a.rom`, 256, `3b0023bd90f2ca1be0b099160a566b044856885d`, `75904783`, ideal |
| `lisa.disk` | Lisa 2/10 and Macintosh XL disk controller | **required** | no | `341-0281-d`, 4096, `a0e484ead2d2315fca261f39fff2f211ff61b0ef`, `e343fe74`, ideal |
| `lisa.disk_lite` | Lisa 2/5 disk controller | optional | no | `341-0290-b`, 4096, `f3164923330a51366a06d9d8a4a01ec7b0d3a8aa`, `bc6364f1`, ideal |
| `lisa.disk_twiggy` | Lisa 1 disk controller | optional | no | `341-0138-f`, 4096, `872211d21386cd9625b3735d7682e2b2ecff05b4`, `edd8d560`, ideal |
| `lisa.sequencer` | Lisa 1 and 2/5 disk controllers' PROM | optional | no | `341-0172-a`, 256, `c7d32f091c3a02a0f8159bf51f6c810d23bd7b9f`, `223f3917`, ideal |
| `lisa.boot_f_high` | Lisa boot ROM, revision F, high byte | optional | no | `341-0175-f`, 8192, `b116e5fada7b9a51f1b6e25757b2814d1b2737a5`, `701b9dab`, ideal |
| `lisa.boot_f_low` | Lisa boot ROM, revision F, low byte | optional | no | `341-0176-f`, 8192, `ac93e6dbe4ce59396d7d191ee3e3e79a504e518f`, `036010b6`, ideal |
| `lisa.boot_xl_high` | Macintosh XL boot ROM, high byte | optional | no | `341-0347-a`, 8192, `82215688b778d8c712a8186235f7981e3dc4dd7f`, `80add605`, ideal |
| `lisa.boot_xl_low` | Macintosh XL boot ROM, low byte | optional | no | `341-0346-a`, 8192, `b0388ee8dbbc51a2d628473dc29b65ce913fcd76`, `edf5222f`, ideal |
| `lisa.video_xl` | Macintosh XL video PROM | optional | no | `341-0348-a`, 256, `ec2533a6bd9e75d02fa69754fb82c7c28f0366ab`, `778fc5d9`, ideal |
| `lisa.disk_800k` | Macintosh XL disk controller for an 800K drive | optional | no | `341-8003-c`, 4096, `aa446b0c4acb4cb6c9d0adfbbea900fb8c04c1e9`, `8c67959a`, ideal |

## Olivetti M20 (`m20`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `m20.rom20f` | M20 ROM, version 2.0f | **required** | no | `m20-20f.bin`, 8192, `149d8513867081d31c73c2965dabb36d5f308041`, `db7198d8`, ideal |
| `m20.rom20d` | M20 ROM, version 2.0d | optional | no | `m20-20d.bin`, 8192, `c7cb9d9900b7b5014fcf1ceb2e45a66a91c564d0`, `cbe265a6`, ideal |
| `m20.rom10` | M20 ROM, version 1.0 | optional | no | `m20.bin`, 8192, `d51025e087a94c55529d7ee8fd18ff4c46d93230`, `5c93d931`, ideal |
| `m20.apb1086` | 8086 card (APB 1086) ROM, version 2.0 | optional | no | `apb-1086-2.0.bin`, 16384, `2bb424afd874cc6562e9642780eaac2391308053`, `8c05be93`, ideal |

## Peters Plus Sprinter (`sprinter`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sprinter.v213` | Sprinter BIOS 2.13 (23 January 2002) | optional | no | `BIOS 2.13 (23 January 2002)`, 262144, `a9ca06b27e7c5b2b5b9ff8fc2d19ee24ed64c258`, `6495575f`, ideal |
| `sprinter.v217` | Sprinter BIOS 2.17 (3 March 2002) | optional | no | `BIOS 2.17 (3 March 2002)`, 262144, `d5c3d10b3b67f9ef87d3ce8a52ae3c33b95b9171`, `3c7f1025`, ideal |
| `sprinter.v300` | Sprinter BIOS 3.00 (7 April 2002) | optional | no | `BIOS 3.00 (7 April 2002)`, 262144, `428dcb1253a88e7b5aedcd68b5bf6d2487592e10`, `193de3da`, ideal |
| `sprinter.v303` | Sprinter BIOS 3.03 (13 May 2003) | optional | no | `BIOS 3.03 (13 May 2003)`, 262144, `ef6d0fe4ec1bae7bda572a4fb3b9497a8910b885`, `fe26f578`, ideal |
| `sprinter.v304` | Sprinter BIOS 3.04 (17 June 2003) | **required** | no | `BIOS 3.04 (17 June 2003)`, 262144, `fb4c9f80651aa87526f141839fb4d6cb86b654c7`, `1729cb5c`, ideal |
| `sprinter.v305` | Sprinter BIOS 3.05 (1 September 2022) | optional | no | `BIOS 3.05 (1 September 2022)`, 262144, `10e4e29bdc058cd4380837fb8831ce4f5977f6b8`, `fe1c2685`, ideal |
| `sprinter.v306` | Sprinter BIOS 3.06 (25 June 2025) | optional | no | `BIOS 3.06 (25 June 2025)`, 262144, `717ed28c59f9533a9b3f9d24098b536a0d3c1573`, `187f4382`, ideal |

## TRS-80 Model II and 12 (`trs80m2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `trs80m2.rom5` | TRS-80 Model II boot ROM: Version 5 (July 1983) | **required** | no | `TRS-80 Model II boot ROM: Version 5 (July 1983)`, 2048, `aee0625bcbd8620b28ab705e15ad9bea804c8476`, `823924b1`, ideal |
| `trs80m2.rom3b` | TRS-80 Model II boot ROM: Version 3, another (May 1982) | optional | no | `TRS-80 Model II boot ROM: Version 3, another (May 1982)`, 2048, `3d797acedd8a71a82c695129ca764f85aa9022b2`, `8edceea7`, ideal |
| `trs80m2.rom3` | TRS-80 Model II boot ROM: Version 3 (May 1982) | optional | no | `TRS-80 Model II boot ROM: Version 3 (May 1982)`, 2048, `f308439ce266df717bfe79adcdad6024b4faa141`, `7a663049`, ideal |
| `trs80m2.rom2` | TRS-80 Model II boot ROM: Version 2 (July 1981) | optional | no | `TRS-80 Model II boot ROM: Version 2 (July 1981)`, 2048, `7107e2cbbe769851a4460680c2deff8e76a101b5`, `c6c71d8b`, ideal |
| `trs80m2.rom1` | TRS-80 Model II boot ROM: Version 1, from floppy disks only | optional | no | `TRS-80 Model II boot ROM: Version 1, from floppy disks only`, 2048, `1c7127fcc99fc351a40d3a3199ba478e783c452e`, `7017a373`, ideal |
| `trs80m2.characters` | TRS-80 Model II characters | **required** | no | `TRS-80 Model II characters`, 2048, `32a29dc202b7fcf21838289cc3bffc51ef943dab`, `04425b03`, ideal |

## Commander X16 (`x16`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `x16.rom` | Commander X16 system ROM | **required** | no | `rom.bin`, 262144, `eaa7b491d412c735a03952405a1112c079948950`, `d3078160`, ideal |

## Xerox 820 (`xerox820`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `xerox820.u64` | Xerox 820 monitor 2.0, first half (U64) | **required** | no | `x820v20.u64`, 2048, `b4ea0ae23d281a687956e8a514cb364a1372678e`, `2fc227e2`, ideal |
| `xerox820.u63` | Xerox 820 monitor 2.0, second half (U63) | **required** | no | `x820v20.u63`, 2048, `4fd2b209a6e6ff9b0c41800eb5228c34a0d7f7ef`, `bc11f834`, ideal |
| `xerox820.u92` | Xerox 820 character ROM (U92) | **required** | no | `x820.u92`, 2048, `ad0ea346aa257a53ad5701f4201896a2b3a0f928`, `b823fa98`, ideal |
| `xerox820.keyboard` | Xerox 820 and 820-II keyboard ROM (8748) | **required** | no | `820iikey.bin`, 1024, `3f05959f54a558b273567b1b4f0c7cdf46d8d9bf`, `8ea3b39b`, ideal |
| `xerox820.u33` | Xerox 820-II monitor 4.01, first part (U33) | optional | no | `v401.u33`, 2048, `194162b3d063b2d1bcad03d0bee51dabce2d1985`, `fe9fa596`, ideal |
| `xerox820.u34` | Xerox 820-II monitor 4.01, second part (U34) | optional | no | `v401.u34`, 2048, `d1de4e11f29799b2024af0412415a07984e58f3a`, `d3137de3`, ideal |
| `xerox820.u35` | Xerox 820-II monitor 4.01, third part (U35) | optional | no | `v401.u35`, 2048, `136f6b1cf2cd93f0b908688394675ef69883f47b`, `bf3096fb`, ideal |
| `xerox820.u57` | Xerox 820-II character ROM (U57) | optional | no | `x820ii.u57`, 2048, `df4470c80611c14fa7ea8591f741fbbecdfe4fd9`, `1a50f600`, ideal |
| `xerox820.u58` | Xerox 820-II character ROM (U58) | optional | no | `x820ii.u58`, 2048, `77f41470b0151945b8d3c3a935fc66409e9157b3`, `aca4b9b3`, ideal |
| `xerox820.bigboard` | Big Board monitor (U67) | optional | no | `bigboard.u67`, 2048, `d51a2cbd0aae80315bda9530275aabfe8305364e`, `5a85a228`, ideal |
| `xerox820.bigboard_font` | Big Board character ROM (U73) | optional | no | `bigboard.u73`, 2048, `7ec73670a4d9d6421a5d6a4c4edc8b7c87923f6c`, `10bf0d81`, ideal |

## Neo6502 (`neo6502`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `neo6502.kernel` | Neo6502 kernel | **required** | yes | `firmware 1.3.0`, 1024, `3626411a1ab28a59f51bdf8b5f5a6a3c4cc144a5`, `58af1651`, ideal |
| `neo6502.basic` | NeoBASIC | **required** | yes | `firmware 1.3.0`, 16790, `29479f35595d0995a7ec29435a5a1572b64f5bf1`, `629cee7a`, ideal |

## Agon Light (`agon`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `agon.mos` | Agon MOS, the operating system in the eZ80's flash | **required** | yes | `MOS.bin`, 108490, `8d8d1feab2b8dec6c5e253555fc140ca0802f5fd`, `15bd0583`, ideal |
| `agon.bbcbasic` | BBC BASIC for Agon 1.06, which is put on the card with a BASIC program | optional | yes | `bbcbasic.bin`, 16201, `124d9b3f146cd66d1018cdd38e8849a521fbb0ca`, `f4352536`, ideal |

## Zorba (`zorba`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `zorba.rom` | Zorba start-up ROM (U47) | **required** | no | `780000.u47`, 4096, `7763f08c801cd36e5a761c6dc9f30a50b3bc482d`, `6d58f2c5`, ideal |
| `zorba.font` | Zorba character ROM (U5) | **required** | no | `773000.u5`, 4096, `29aee7ee657778c46e9800abd4955e6d4b33ef68`, `d0a2f8fc`, ideal |

## Bondwell (`bondwell`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `bondwell.14.rom` | Bondwell 12 and 14 start-up ROM | **required** | no | `bw14boot.ic41`, 4096, `eefe5ad6b1ef77a1caf0af743b74de5fa1c4c19d`, `782fe341`, ideal |
| `bondwell.14.font` | Bondwell 12 and 14 character ROM | **required** | no | `bw14char.ic1`, 4096, `50132b759a6d84c22c387c39c0f57535cd380411`, `f9dd68b5`, ideal |
| `bondwell.14.font.german` | Bondwell 14 character ROM, German | optional | no | `gcrd.bin`, 4096, `5a0b2f47c66fe8db6f58d348ac29074a4db51258`, `638f3e1d`, ideal |
| `bondwell.2.rom` | Bondwell 2 start-up ROM 2.0 | optional | no | `bw2-20.ic8`, 4096, `a3e2ba4edd50ff8424bb0675bdbb3b9f13c04c9d`, `86f36471`, ideal |
| `bondwell.2.rom12` | Bondwell 2 start-up ROM 1.2 | optional | no | `bw2-12.ic8`, 4096, `430b232631eee9b715151b8d191b7eb9449ac513`, `0ab42d10`, ideal |

## Otrona Attache (`attache`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `attache.rom` | Attache start-up ROM, revision H | **required** | no | `u252revh.bin`, 4096, `d526cf23bfe0f8f9bcde812cd864a2a4cbc8b673`, `a06f0bdf`, ideal |
| `attache.font` | Attache character ROM | **required** | no | `u416vid.bin`, 4096, `7b9e9db575e77ce2f479eb9ae913528e4f0d125d`, `e376ec59`, ideal |
| `attache.attributes` | Attache attribute PROM | **required** | no | `u413.bin`, 256, `43450c747db1394466eabe5c26a61bf75a4f3b52`, `5b60e622`, ideal |
| `attache.romg` | Attache start-up ROM, revision G | optional | no | `u252revg.bin`, 4096, `845afd9ed2fd2b28c39921d8f2ba99e5295e0330`, `113136b7`, ideal |
| `attache.romf` | Attache start-up ROM, revision F | optional | no | `u252revf.bin`, 4096, `5b1b348301b2f76b1f250ba68bb8733fc15d18c2`, `b49eb3b2`, ideal |

## Visual 1050 (`v1050`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `v1050.rom` | Visual 1050 start-up ROM, 1.2 | **required** | no | `e244-032.u86`, 8192, `374db7a38a9e9230834ce015006e2f1996b9609a`, `46f847a7`, ideal |
| `v1050.display` | Visual 1050 display ROM, 1.1 | **required** | no | `e244-033.u77`, 8192, `bc0015f5b14f98110e652eef9f7c57c614683be5`, `c0502b66`, ideal |

## Regnecentralen RC702 Piccolo (`rc702`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rc702.rom` | RC702 start-up ROM (ROA375) | **required** | no | `roa375.ic66`, 2048, `306af9fc779e3d4f51645ba04f8a99b11b5e6084`, `034cf9ea`, ideal |
| `rc702.font` | Piccolo character ROM (ROA296) | **required** | no | `roa296.rom`, 2048, `efb8b1ece5f9eeca948202a6396865f26134ff2f`, `7d7e4548`, ideal |
| `rc702.graphics` | Piccolo block graphics ROM (ROA327) | **required** | no | `roa327.rom`, 2048, `201ae9e4ac3812577244b9c9044fadd04fb2b82f`, `bed7ddb0`, ideal |
| `rc702.rob357` | RC703 start-up ROM (ROB357) | optional | no | `rob357.rom`, 2048, `7190d3a898bcbfa212178a4d36afc32bbbc166ef`, `dcf84a48`, ideal |
| `rc702.rob358` | RC700 start-up ROM (ROB358) | optional | no | `rob358.rom`, 2048, `5fb1eb8df1b853b931e670a2ff8d062c1bd8d6bc`, `254aa89e`, ideal |

## Iskra Delta Partner (`idpartner`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `idpartner.wfg` | Partner WF/G start-up ROM | **required** | no | `partnerwfg.e51`, 2048, `22b23969d38cf2b400be0042dbdd6f8cff2536be`, `81a2a3db`, ideal |
| `idpartner.fg` | Partner 1F/G and 2F/G start-up ROM | optional | no | `partner1fg.e51`, 2048, `05379c75d6ceb338e49958576f3a1c844f202a00`, `571e297a`, ideal |
| `idpartner.font` | Partner graphics card character ROM | **required** | no | `gdp_chgi.ic46`, 4096, `7c7c2d855fdfb90c86ed47c1b33c354c922ed4d0`, `f4aaf0dd`, ideal |
| `idpartner.gdpfont` | Thomson EF9365/EF9367 character ROM | **required** | no | `charset_ef9365.rom`, 480, `0f9a64d217a0f7f04ee0720d49c5b680ad0ae359`, `8d3053be`, ideal |

## Ampro Little Board (`ampro`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ampro.boot` | Little Board Boot ROM 2.0 | optional | no | `boot`, 4096, `5466f7d28c1a04cfbf328095cb35ad1525e91f44`, `b3524046`, ideal |
| `ampro.scsi` | Little Board SCSI Boot ROM 1.2 | **required** | no | `scsi`, 4096, `0ab1ff65cf6d3c1a713a8ac5c1ee4c662ac3da0c`, `8eb20e5d`, ideal |
| `ampro.monitor` | Little Board Monitor 2.1 | optional | no | `mntr`, 4096, `936410f414b1e71445253840eea0045545e4ff0b`, `d59d0909`, ideal |

## Amstrad PcW16 (`pcw16`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pcw16.system` | PcW16 flash memory with system 1.12 | **required** | no | `pcw045.sys`, 524288, `8a5c05de92e7b2c5acdfb038217503ad363285b5`, `c642f498`, ideal |

## LSI Octopus (`octopus`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `octopus.rom` | LSI Octopus: system PROM 18B | **required** | no | `LSI Octopus: system PROM 18B`, 16384, `41b8729c4c9074914fd4ea181c8b6d4805ee2b93`, `b5b4518d`, ideal |

## NedoPC ZX Evolution, TS-Configuration (`tsconf`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tsconf.bios2024` | TS-Configuration ROM, 28 July 2024 | **required** | no | `28 July 2024`, 65536, `9cee82d4a6212686358a50b0fd5a2981b3323ab6`, `19f8ad7b`, ideal |
| `tsconf.bios` | TS-Configuration ROM, December 2021 | optional | no | `December 2021`, 65536, `820d3539de115141daff220a3cb733fc880d1bab`, `b060b0d9`, ideal |

## Husky Hunter (`husky`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `husky.hc19jul.0` | Husky: HC19JUL, chip 0 | optional | no | `Husky: HC19JUL, chip 0`, 8192, `7f3d5a581a8f4a7ea6ef1eb93881f64dbb6af65b`, `4657cf89`, ideal |
| `husky.hc19jul.1` | Husky: HC19JUL, chip 1 | optional | no | `Husky: HC19JUL, chip 1`, 8192, `5a594820753a1389999d5c21dd7c9c01672d92f2`, `1cf2553f`, ideal |
| `husky.hc19jul.2` | Husky: HC19JUL, chip 2 | optional | no | `Husky: HC19JUL, chip 2`, 8192, `fef28f00767cb4d52e56fe7ee993fa92a2c77a1f`, `6e91e6a5`, ideal |
| `husky.hc19jul.3` | Husky: HC19JUL, chip 3 | optional | no | `Husky: HC19JUL, chip 3`, 8192, `252d4cdff1ac19c4b1dc2d6dcf13f108d485bd4c`, `595d36f4`, ideal |
| `husky.hs19jul.0` | Husky: HS19JUL, chip 0 | optional | no | `Husky: HS19JUL, chip 0`, 8192, `36dff5a25212c19fd8b88fe7288012ba6015fd31`, `c42ab5d5`, ideal |
| `husky.hs19jul.1` | Husky: HS19JUL, chip 1 | optional | no | `Husky: HS19JUL, chip 1`, 8192, `fd29ea1d2e9de094d2974bbc0fe47c4f2e99e43f`, `b753891f`, ideal |
| `husky.hs19jul.2` | Husky: HS19JUL, chip 2 | optional | no | `Husky: HS19JUL, chip 2`, 8192, `26e79a1382fc051f84c46f6add223ffe46a22036`, `a75a5eef`, ideal |
| `husky.hs19jul.3` | Husky: HS19JUL, chip 3 | optional | no | `Husky: HS19JUL, chip 3`, 8192, `dd445c8af2315e6fe02e7e7a4a0dcc0f22778b7c`, `ea430f24`, ideal |
| `husky.hc03jun.0` | Husky: HC03JUN, chip 0 | optional | no | `Husky: HC03JUN, chip 0`, 8192, `5c34da226a93b414fadadc7fa3fadaa2c11bb34a`, `e08096e5`, ideal |
| `husky.hc03jun.1` | Husky: HC03JUN, chip 1 | optional | no | `Husky: HC03JUN, chip 1`, 8192, `2f51bd07245118d03524684ceb63df97f11bffcb`, `ff961693`, ideal |
| `husky.hc03jun.2` | Husky: HC03JUN, chip 2 | optional | no | `Husky: HC03JUN, chip 2`, 8192, `3a7b49ec83e6612ac23149ea1f0ae4ff7a90a258`, `be6cf4d3`, ideal |
| `husky.hc03jun.3` | Husky: HC03JUN, chip 3 | optional | no | `Husky: HC03JUN, chip 3`, 8192, `ef2821c9ce1c1375326d80cad3bfc74e75548172`, `8fd629d1`, ideal |
| `husky.hunter.9g06h.0` | Husky Hunter: DEMOS 2.2, 9G06h, chip 0 | optional | no | `Husky Hunter: DEMOS 2.2, 9G06h, chip 0`, 32768, `917d0d7983ab735b24e36b1e75b948c444105f28`, `ccc57737`, ideal |
| `husky.hunter.9g06h.1` | Husky Hunter: DEMOS 2.2, 9G06h, chip 1 | optional | no | `Husky Hunter: DEMOS 2.2, 9G06h, chip 1`, 32768, `734d37505cf4c3c8effc75dedd129311a9b20a38`, `8b1b18c7`, ideal |
| `husky.hunter.9gplus.0` | Husky Hunter: DEMOS 2.2, 9G+, chip 0 | optional | no | `Husky Hunter: DEMOS 2.2, 9G+, chip 0`, 32768, `b0240ecfc95d32e960179af2bfa97fe5b38f7440`, `77f80f33`, ideal |
| `husky.hunter.9gplus.1` | Husky Hunter: DEMOS 2.2, 9G+, chip 1 | optional | no | `Husky Hunter: DEMOS 2.2, 9G+, chip 1`, 32768, `5debc00037259be0d017c34e54ef4992cd6c0b38`, `2c8f05fb`, ideal |
| `husky.hunter2.9g08h.0` | Husky Hunter 2: DEMOS 2.21, 9G08h V4, chip 0 | optional | no | `Husky Hunter 2: DEMOS 2.21, 9G08h V4, chip 0`, 32768, `b11dbf24faf648596d92b1823e25a8e4fb7f542c`, `694d252c`, ideal |
| `husky.hunter2.9g08h.1` | Husky Hunter 2: DEMOS 2.21, 9G08h V4, chip 1 | optional | no | `Husky Hunter 2: DEMOS 2.21, 9G08h V4, chip 1`, 32768, `d84f2bbd2e9e052bd161a313c240a67918f774ad`, `82901642`, ideal |

## Psion Organiser (`psion2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `psion2.font` | Organiser: HD44780 character generator (hd44780_a00.bin) | optional | no | `HD44780 character generator (hd44780_a00.bin)`, 4096, `65cf075a988cdcbb316b9afdd0529b374a1a65ec`, `e459877c`, ideal |
| `psion2.font.lz` | Organiser: LZ character generator (psion_lz_charset.bin) | optional | no | `LZ character generator (psion_lz_charset.bin)`, 4096, `aef544548b783d608a7d55456f6c46f421a11ed7`, `44bff6f6`, ideal |
| `psion2.cm.24` | Organiser II CM (1986): Version 2.4, English | optional | no | `Organiser II CM (1986): Version 2.4, English`, 32768, `736997f0db9a9ee50d6785636bdc3f8ff1c33c66`, `f6798394`, ideal |
| `psion2.cm.26` | Organiser II CM (1986): Version 2.6, English | optional | no | `Organiser II CM (1986): Version 2.6, English`, 32768, `e0a3168c96a3f0b37b8698e86574e40597fe3c62`, `21b7c94c`, ideal |
| `psion2.cm.33` | Organiser II CM (1986): Version 3.3, English | optional | no | `Organiser II CM (1986): Version 3.3, English`, 32768, `6deea00fe648bddae1d61a22858023bc80277ea0`, `5c10b167`, ideal |
| `psion2.cm.33f` | Organiser II CM (1986): Version 3.3, French | optional | no | `Organiser II CM (1986): Version 3.3, French`, 32768, `82b96f11a0abfc1931b6022b84733d975ad7ab2b`, `4d626ce2`, ideal |
| `psion2.cm.36f` | Organiser II CM (1986): Version 3.6, French | optional | no | `Organiser II CM (1986): Version 3.6, French`, 32768, `a5ef3bb92190a257cb0e94d58b2c23935436edeb`, `beabe0f5`, ideal |
| `psion2.cm.37m` | Organiser II CM (1986): Version 3.7, eleven languages | optional | no | `Organiser II CM (1986): Version 3.7, eleven languages`, 65536, `34a6d9e2bb4941740b8bcf6b9b46a34b0ae0be5a`, `5be1aa1d`, ideal |
| `psion2.xp.24` | Organiser II XP (1986): Version 2.4, English | optional | no | `Organiser II XP (1986): Version 2.4, English`, 32768, `c3818f3f0865cc235905bd7ef6cba325e44fa076`, `3407062c`, ideal |
| `psion2.xp.26` | Organiser II XP (1986): Version 2.6, English | optional | no | `Organiser II XP (1986): Version 2.6, English`, 32768, `af72d94ccee1fa1dade8776bdbd39920665a68b7`, `a81db40f`, ideal |
| `psion2.xp.31` | Organiser II XP (1986): Version 3.1, English | optional | no | `Organiser II XP (1986): Version 3.1, English`, 32768, `af5e82f62a149ff0dfa6e60414c928649a2abaaa`, `cb10b6bf`, ideal |
| `psion2.la.30hp` | Organiser II LA (1986): Version 3.0, Hand Held Products | optional | no | `Organiser II LA (1986): Version 3.0, Hand Held Products`, 32768, `c556d53f70bf5ecae756b2ebfc6d954912316bbe`, `50192528`, ideal |
| `psion2.la.33` | Organiser II LA (1986): Version 3.3, English | optional | no | `Organiser II LA (1986): Version 3.3, English`, 32768, `e5d4ee6b1cde310a2970ffcc6f29a0ce09b08c46`, `02668ed4`, ideal |
| `psion2.la.34g` | Organiser II LA (1986): Version 3.4, German | optional | no | `Organiser II LA (1986): Version 3.4, German`, 32768, `dab8bd6a41a5fd509c5ad4b0b0ab80d14f2c421a`, `13a92c4b`, ideal |
| `psion2.la.36` | Organiser II LA (1986): Version 3.6, English | optional | no | `Organiser II LA (1986): Version 3.6, English`, 32768, `94f15bd06bd750be70fa4a4ab588237c5a703f65`, `7442c7f6`, ideal |
| `psion2.la.36f` | Organiser II LA (1986): Version 3.6, French | optional | no | `Organiser II LA (1986): Version 3.6, French`, 32768, `98f303273e570e94a1e25a58cf1ffcec0db32165`, `036ef00e`, ideal |
| `psion2.la.36g` | Organiser II LA (1986): Version 3.6, German | optional | no | `Organiser II LA (1986): Version 3.6, German`, 32768, `81d665ce0fa325996d52004655349162093d60a6`, `33c6b4d4`, ideal |
| `psion2.la.37m` | Organiser II LA (1986): Version 3.7, eleven languages | optional | no | `Organiser II LA (1986): Version 3.7, eleven languages`, 65536, `c7fbd6c8e47c9b7d5f636e9f56e911b363d6796b`, `7ee3a1bc`, ideal |
| `psion2.lz.42` | Organiser II LZ (1989): Version 4.2, English, French, German | optional | no | `Organiser II LZ (1989): Version 4.2, English, French, German`, 65536, `ee8315ae872463068d805c6e0b71f62ae8eb65be`, `f2d6ad47`, ideal |
| `psion2.lz.44` | Organiser II LZ (1989): Version 4.4, English, French, German | optional | no | `Organiser II LZ (1989): Version 4.4, English, French, German`, 65536, `dde0ba69a4a7f02b610ad6bd69a8b8552b060223`, `4a0a990b`, ideal |
| `psion2.lz.45` | Organiser II LZ (1989): Version 4.5, English, French, German | optional | no | `Organiser II LZ (1989): Version 4.5, English, French, German`, 65536, `cb64152c2418bf730c89999d1b13c1d1ada1f082`, `f95d8f39`, ideal |
| `psion2.lz.45i` | Organiser II LZ (1989): Version 4.5, English, Spanish, Italian | optional | no | `Organiser II LZ (1989): Version 4.5, English, Spanish, Italian`, 65536, `39f061c4b94a1371bfe62484828a8ce424d7315c`, `202b556d`, ideal |
| `psion2.lz.45s` | Organiser II LZ (1989): Version 4.5, English, Swedish, Danish | optional | no | `Organiser II LZ (1989): Version 4.5, English, Swedish, Danish`, 65536, `fcd00864a0cc617e61997240945ea70a8e9fa211`, `2d082d7f`, ideal |
| `psion2.lz.46` | Organiser II LZ (1989): Version 4.6, English, French, German | optional | no | `Organiser II LZ (1989): Version 4.6, English, French, German`, 65536, `cf460c81cadb53eddb7afd8dadecbe8c38ea3fc2`, `22715f48`, ideal |
| `psion2.lz.46i` | Organiser II LZ (1989): Version 4.6, English, Spanish, Italian | optional | no | `Organiser II LZ (1989): Version 4.6, English, Spanish, Italian`, 65536, `f1821ad179b018d6b22129ef4e8e8b23f452b2f6`, `ee50b6e9`, ideal |
| `psion2.lz64.42` | Organiser II LZ64 (1989): Version 4.2, English, French, German | optional | no | `Organiser II LZ64 (1989): Version 4.2, English, French, German`, 65536, `4255bc2abfc6f6cb666c0464a86d4ac98050268e`, `2df76f5a`, ideal |
| `psion2.lz64.43` | Organiser II LZ64 (1989): Version 4.3, English, French, German | optional | no | `Organiser II LZ64 (1989): Version 4.3, English, French, German`, 65536, `46c2da1cfe991c0c1f2486e4aa28388767937ddd`, `57e7a372`, ideal |
| `psion2.lz64.44` | Organiser II LZ64 (1989): Version 4.4, English, French, German | optional | no | `Organiser II LZ64 (1989): Version 4.4, English, French, German`, 65536, `5a44390f63fc8c1bc94299ab2eb291bc3a5b989a`, `aa487913`, ideal |
| `psion2.lz64.45` | Organiser II LZ64 (1989): Version 4.5, English, French, German | optional | no | `Organiser II LZ64 (1989): Version 4.5, English, French, German`, 65536, `43f97549d2060840aa6313d526000530f384a08f`, `4fbd5d88`, ideal |
| `psion2.lz64.46a` | Organiser II LZ64 (1989): Version 4.6a, English, French, German | optional | no | `Organiser II LZ64 (1989): Version 4.6a, English, French, German`, 65536, `f1cdd6ef43cd65ef18e148deca0500f0c1ad2f80`, `9b0d5a7a`, ideal |
| `psion2.lz64.46b` | Organiser II LZ64 (1989): Version 4.6b, English, French, German | optional | no | `Organiser II LZ64 (1989): Version 4.6b, English, French, German`, 65536, `eddd0c3a2881667a1485b0d66f82f8c7792995c2`, `8d1101e2`, ideal |
| `psion2.lz64.46i` | Organiser II LZ64 (1989): Version 4.6, English, Spanish, Italian | optional | no | `Organiser II LZ64 (1989): Version 4.6, English, Spanish, Italian`, 65536, `1b4af43657bbd3ecd92f370762bde166047b85e2`, `c96c7e65`, ideal |
| `psion2.lz64.46s` | Organiser II LZ64 (1989): Version 4.6, English, Swedish, Danish | optional | no | `Organiser II LZ64 (1989): Version 4.6, English, Swedish, Danish`, 65536, `7f9e2d591d59ecfb0822d7067c2fe59542ea16dd`, `328d9772`, ideal |
| `psion2.org1.1` | Organiser (1984): The Organiser I's | optional | no | `Organiser (1984): The Organiser I's`, 4096, `a3320ea8ac3ab9e0039ee16f7c571731adde5869`, `7e2609c1`, ideal |

## Psion Series 3 (`psion3`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `psion3.3a.340` | 3a: version 3.40, English | optional | no | `3a: version 3.40, English`, 2097152, `3eb4e7f1fc5611a4d6e65d27d336969ebae94395`, `f0adf12c`, ideal |
| `psion3.3a.340us` | 3a: version 3.40, American | optional | no | `3a: version 3.40, American`, 2097152, `9dfcb02af268797a15b070ac62e29689f2d18c86`, `6028294b`, ideal |
| `psion3.3a.340i` | 3a: version 3.40, Italian | optional | no | `3a: version 3.40, Italian`, 2097152, `c4ed29db1c799fda53acf909a5ef553b4953dc32`, `0e54df7b`, ideal |
| `psion3.3a.341g` | 3a: version 3.41, German | optional | no | `3a: version 3.41, German`, 2097152, `fbb9c3356cf8b1d89b8cf50fc12175568c74ce3e`, `1f21cb0a`, ideal |
| `psion3.3a.343r` | 3a: version 3.43, Russian | optional | no | `3a: version 3.43, Russian`, 2097152, `24953197f5175596593e5e4045846812ca9b82e3`, `ada4da36`, ideal |
| `psion3.3a.322` | 3a: version 3.22, English | optional | no | `3a: version 3.22, English`, 1048576, `c1a320b43280cfdb74fc1cb1363fca88dd187487`, `fafa3820`, ideal |
| `psion3.3.191` | 3: version 1.91, English, French, German, Spanish, Italian | optional | no | `3: version 1.91, English, French, German, Spanish, Italian`, 524288, `cf427216e37930e5edf33fe6c29b551d12e3971a`, `2d6846d8`, ideal |
| `psion3.3.180` | 3: version 1.80, English, French, German, Italian | optional | no | `3: version 1.80, English, French, German, Italian`, 524288, `b349465683ecaebc31b4188469b7c73c7eec00f8`, `e30cc1ab`, ideal |
| `psion3.3.177.1` | 3: version 1.77, English, chip 1 | optional | no | `3: version 1.77, English, chip 1`, 131072, `1b3f7b2da9cc2f189e88a9aa01fdb6fad7598925`, `73ba99fa`, ideal |
| `psion3.3.177.2` | 3: version 1.77, English, chip 2 | optional | no | `3: version 1.77, English, chip 2`, 262144, `48cce7dd219fb776bffe247c48ba070a89bff121`, `e868c250`, ideal |
| `psion3.3s.191` | 3s: version 1.91, English | optional | no | `3s: version 1.91, English`, 524288, `582ffba8ec81960b2db283ef0c280a6d8444414f`, `8b4cfa7a`, ideal |
| `psion3.3c.520` | 3c: version 5.20, English | optional | no | `3c: version 5.20, English`, 2097152, `23e7570ddbecbfd50953ce6a6b7ead7128814402`, `d8e672ca`, ideal |
| `psion3.3c.523g` | 3c: version 5.23, German | optional | no | `3c: version 5.23, German`, 2097152, `0fb0a0a2c713d007b564b9ea9213cff95765495d`, `3b53f7e8`, ideal |
| `psion3.3mx.616` | 3mx: version 6.16, English | optional | no | `3mx: version 6.16, English`, 2097152, `8c657414513ed57ccf6beddc65dca1fe5ab600fb`, `10011d9d`, ideal |
| `psion3.3mx.617d` | 3mx: version 6.17, Dutch | optional | no | `3mx: version 6.17, Dutch`, 2097152, `7fee6ac2d386f61c7a01cf91033a79a9c2532c6e`, `900752c8`, ideal |
| `psion3.3mx.620f` | 3mx: version 6.20, French | optional | no | `3mx: version 6.20, French`, 2097152, `26588937d811adf08b973a0188927707d1f6a6e4`, `b4fc57f4`, ideal |
| `psion3.pocketbook.191` | Pocket Book: version 1.91, Acorn's | optional | no | `Pocket Book: version 1.91, Acorn's`, 524288, `9db07b3de9bcb9cc0c56c9a6fb35b9653eba68b3`, `875a804b`, ideal |
| `psion3.pocketbook2.130` | Pocket Book II: version 1.30, Acorn's | optional | no | `Pocket Book II: version 1.30, Acorn's`, 2097152, `2d29a7ac5ec4d6bf63bd7d93cc3763e0f9763136`, `d7ba3a50`, ideal |
| `psion3.siena.420` | Siena: version 4.20, English | optional | no | `Siena: version 4.20, English`, 1048576, `fe0e46540e0aac5aabb2dd1b96689da41e8f55fb`, `641f8e7c`, ideal |
| `psion3.siena.408` | Siena: version 4.08, English | optional | no | `Siena: version 4.08, English`, 1048576, `250f43d327fbd5eea0b6ac4a7d7f514072b738f4`, `222a7fd4`, ideal |
| `psion3.siena.421f` | Siena: version 4.21, French | optional | no | `Siena: version 4.21, French`, 1048576, `d1e12b305cd2de7dbf6b1a342adb7bf196d7abcb`, `104691d6`, ideal |
| `psion3.workabout.240` | Workabout: version 2.40 | optional | no | `Workabout: version 2.40`, 2097152, `d155edf7995c2a799525b53079fff9fb68789f0f`, `4ef1d380`, ideal |
| `psion3.workabout.100` | Workabout: version 1.00 | optional | no | `Workabout: version 1.00`, 1048576, `316fdc6c54629470f1af3295c46a2e7d58ebdca9`, `8fd7c127`, ideal |
| `psion3.workabout.024` | Workabout: version 0.24, a test version | optional | no | `Workabout: version 0.24, a test version`, 2097152, `5c35eea431f975cdefc770697a88fe62a1e7af7f`, `6e7e3016`, ideal |
| `psion3.workaboutmx.720` | Workabout mx: version 7.20 | optional | no | `Workabout mx: version 7.20`, 2097152, `9d8aa1e45f52e7fcb52d6e81ac47f60d1104c35d`, `63734683`, ideal |
| `psion3.hc.172.1` | HC 100: version 1.72, chip 1 | optional | no | `HC 100: version 1.72, chip 1`, 131072, `a9348eeb223cdc767e434ec34beae546defab108`, `5ba21d09`, ideal |
| `psion3.hc.172.2` | HC 100: version 1.72, chip 2 | optional | no | `HC 100: version 1.72, chip 2`, 131072, `c6154cd948260729e079c47dea47def5cdc99a36`, `4436f332`, ideal |
| `psion3.hc.170.1` | HC 100: version 1.70, chip 1 | optional | no | `HC 100: version 1.70, chip 1`, 131072, `e49273a3d97d5ffb9f9b5958ad031aeedb40af01`, `f733a7ab`, ideal |
| `psion3.hc.170.2` | HC 100: version 1.70, chip 2 | optional | no | `HC 100: version 1.70, chip 2`, 131072, `61344cd38928183b0e2c58ebfe92984518d8e731`, `edd6a78d`, ideal |
| `psion3.hc.164.1` | HC 100: version 1.64, chip 1 | optional | no | `HC 100: version 1.64, chip 1`, 131072, `80d01396a626387e662ffb8da746eb863a040072`, `33d2a85e`, ideal |
| `psion3.hc.164.2` | HC 100: version 1.64, chip 2 | optional | no | `HC 100: version 1.64, chip 2`, 131072, `ef1a9cb651bf8020a6428f0044c01d8603ac225f`, `12da077a`, ideal |
| `psion3.mc.212.low` | MC 200: version 2.12, low bytes | optional | no | `MC 200: version 2.12, low bytes`, 131072, `50a01bbd653bbdffb59e37753a3ddd8c1f677ca5`, `ff346271`, ideal |
| `psion3.mc.212.high` | MC 200: version 2.12, high bytes | optional | no | `MC 200: version 2.12, high bytes`, 131072, `3d31b36daa239b0b80ec74855ecfa59fb05c9aaa`, `4f266410`, ideal |
| `psion3.mc.126.low` | MC 400: version 1.26, low bytes | optional | no | `MC 400: version 1.26, low bytes`, 131072, `8a89a3aa1811e3e41da0e3849c9d98ad61362b33`, `2c569929`, ideal |
| `psion3.mc.126.high` | MC 400: version 1.26, high bytes | optional | no | `MC 400: version 1.26, high bytes`, 131072, `dd630d5905601217dfbae183d3df621f98a82fd3`, `e5a63fae`, ideal |
| `psion3.mcword.260.low` | MC Word: version 2.60, English, low bytes | optional | no | `MC Word: version 2.60, English, low bytes`, 131072, `18bed2f8dfde458953eca2d0c21c4a94ba83bdf1`, `b4f2e560`, ideal |
| `psion3.mcword.260.high` | MC Word: version 2.60, English, high bytes | optional | no | `MC Word: version 2.60, English, high bytes`, 131072, `751d9efd44c4bedaad77ef2ef8a16605eb88787c`, `abe679da`, ideal |
| `psion3.mcword.260g.low` | MC Word: version 2.60, German, low bytes | optional | no | `MC Word: version 2.60, German, low bytes`, 131072, `b84de4c30c78aa6cb9f453ebbe54bf53ae00a842`, `5a92ee9a`, ideal |
| `psion3.mcword.260g.high` | MC Word: version 2.60, German, high bytes | optional | no | `MC Word: version 2.60, German, high bytes`, 131072, `9aa665e4e6bc111ffb4bd24c0eeb7da91962e902`, `088bc86d`, ideal |
| `psion3.pocketbook.spell` | Pocket Book: spelling checker, on a disk | optional | no | `Pocket Book: spelling checker, on a disk`, 524288, `560a425a19b3f3d12da9a0e2127f2c67aa829082`, `2e55032a`, ideal |
| `psion3.mc200.disk` | MC 200: system disk | optional | no | `MC 200: system disk`, 131072, `a4ae14bfb30525033e681558e0aa5e4c5b21c62e`, `8d7dab78`, ideal |
| `psion3.mc400.disk` | MC 400: system disk | optional | no | `MC 400: system disk`, 131072, `2ba5dcdb07986f53ac97ca2e397ded0fc839a70a`, `2ee09e83`, ideal |
| `psion3.mcword.disk` | MC Word: system disk | optional | no | `MC Word: system disk`, 262144, `5bc99c5430ad631dd094a0f99c2963a8c32b0556`, `c7f8ad21`, ideal |

## Apricot PC (`apricot`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `apricot.ve009.low` | Apricot PC: ROM Ve009 (October 1984), low bytes | **required** | no | `Apricot PC: ROM Ve009 (October 1984), low bytes`, 8192, `0d7a2b61e17966462b555115f962a175fadcf72a`, `0c217cc2`, ideal |
| `apricot.ve009.high` | Apricot PC: ROM Ve009 (October 1984), high bytes | **required** | no | `Apricot PC: ROM Ve009 (October 1984), high bytes`, 8192, `c801bbf904815f76ec6463e948f57e0118a26292`, `7c27f36c`, ideal |
| `apricot.ve007.low` | Apricot PC: ROM Ve007 (April 1984), low bytes | optional | no | `Apricot PC: ROM Ve007 (April 1984), low bytes`, 8192, `569133b0266ce3563b21ae36fa5727308797deee`, `e74e14d1`, ideal |
| `apricot.ve007.high` | Apricot PC: ROM Ve007 (April 1984), high bytes | optional | no | `Apricot PC: ROM Ve007 (April 1984), high bytes`, 8192, `cc2b2392f1b4c04bb6ec8ee26f8122242c02e572`, `b04fb83e`, ideal |
| `apricot.f1.low` | Apricot F1 and F2: ROM 1.6 (November 1984), low bytes | optional | no | `Apricot F1 and F2: ROM 1.6 (November 1984), low bytes`, 16384, `80b97f5b2111daf112c69b3f58d1541a4ba69da0`, `be018be2`, ideal |
| `apricot.f1.high` | Apricot F1 and F2: ROM 1.6 (November 1984), high bytes | optional | no | `Apricot F1 and F2: ROM 1.6 (November 1984), high bytes`, 16384, `e62bed409eb3198f4848f85fccd171cd0745c7c0`, `bbba77e2`, ideal |
| `apricot.portable.low` | Apricot Portable: ROM 3.1 (September 1985), low bytes | optional | no | `Apricot Portable: ROM 3.1 (September 1985), low bytes`, 16384, `c7ab0e5ced477802e37f9232b5673f276b8f5623`, `0572add2`, ideal |
| `apricot.portable.high` | Apricot Portable: ROM 3.1 (September 1985), high bytes | optional | no | `Apricot Portable: ROM 3.1 (September 1985), high bytes`, 16384, `8418682dcc0c52416d7d851760fea44a3cf2f914`, `3903674b`, ideal |

## Victor 9000 (`victor9000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `victor9000.universal.fe` | Victor 9000: ROM Universal (F3F7), at FE000 | **required** | no | `Victor 9000: ROM Universal (F3F7), at FE000`, 4096, `8784e9aa7eb9439f81e18b8e223c94714e033911`, `25c7a59f`, ideal |
| `victor9000.universal.ff` | Victor 9000: ROM Universal (F3F7), at FF000 | **required** | no | `Victor 9000: ROM Universal (F3F7), at FF000`, 4096, `eccf428f62ef94ab85f4a43ba59ae6a066244a66`, `496c7467`, ideal |
| `victor9000.old.fe` | Victor 9000: ROM The first, at FE000 | optional | no | `Victor 9000: ROM The first, at FE000`, 4096, `b22f7e5d66404185395d8effbf57efded0079a92`, `3d615fd7`, ideal |
| `victor9000.old.ff` | Victor 9000: ROM The first, at FF000 | optional | no | `Victor 9000: ROM The first, at FF000`, 4096, `3ee8e0c15186bbd5768b550ecc1fa3b6b1dbb928`, `9209df0e`, ideal |
| `victor9000.motor` | Victor 9000: the disk motors' 8048 (36080) | **required** | no | `Victor 9000: the disk motors' 8048 (36080)`, 1024, `b3a11bb65105db66ae1985b6f482aab6ea1da38b`, `9bf49f7d`, ideal |
| `victor9000.gcr` | Victor 9000: the disk controller's GCR table (100836-001) | **required** | no | `Victor 9000: the disk controller's GCR table (100836-001)`, 2048, `6eeff3d2063ae2d97452101aa61e27ef83a467e5`, `adc601bd`, ideal |
| `victor9000.keyboard` | Victor 9000: the keyboard's 8021 (20-8021-139) | **required** | no | `Victor 9000: the keyboard's 8021 (20-8021-139)`, 1024, `61d92ba90f98f8978bbd9303c1ac3134cde8cdcb`, `0fe9d53d`, ideal |

## Zenith Z-100 (`z100`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `z100.monitor` | Zenith Z-100: monitor ROM | **required** | no | `Zenith Z-100: monitor ROM`, 16384, `69e492891cceb143a685315efe0752981a2d8143`, `b21f0392`, ideal |
| `z100.keyboard` | Zenith Z-100: the keyboard's 8041A (444-109) | **required** | no | `Zenith Z-100: the keyboard's 8041A (444-109)`, 1024, `0e89649364d25cf2d8669d2a293ee162e274cb64`, `45181029`, ideal |
| `z100.memory` | Zenith Z-100: memory decoder PROM (444-104) | **required** | no | `Zenith Z-100: memory decoder PROM (444-104)`, 256, `5d4bafeaa4593e419bf94dba9e44c8b2be58727b`, `46edd69d`, ideal |
| `z100.video` | Zenith Z-100: video RAM mapping PROM (444-127) | **required** | no | `Zenith Z-100: video RAM mapping PROM (444-127)`, 256, `217673d679d5b12ab9e8b5fd302585b58a44aca1`, `4163da5b`, ideal<br>`Zenith Z-100: video RAM mapping PROM (444-127), an older dump`, 256, `2b62b939d704d90edf59923a8a1a51ef1902f4d7`, `ac386f6b`, acceptable |

## Commodore 65 (`c65`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `c65.rom.911001` | C65 system ROM V0.9B.911001 (C65) | **required** | no | `911001`, 131072, `129b9a2611edaebaa028ac3e3f444927c8b1fc5d`, `0888b50f`, ideal |
| `c65.rom.911001-bobek` | C65 system ROM V0.9B.911001, without the demo in its spare space | optional | no | `911001-bobek`, 131072, `fcad6302e315bc84d9ddc2766ea00f08a6237383`, `24265fe4`, ideal |
| `c65.rom.910828` | C65 system ROM V0.9B.910828 (C64DX) | optional | no | `910828`, 131072, `b63d970727a2b8da72a0a8e234f3c30a20cbcb26`, `3ee40b06`, ideal |
| `c65.rom.910725` | C65 system ROM V0.9B.910722 (C64DX) | optional | no | `910725`, 131072, `0e2ffda542eb813ff2af18d02e70be78b5d66690`, `9f9f3707`, ideal |
| `c65.rom.910626` | C65 system ROM V0.9B.910626 (C64DX) | optional | no | `910626`, 131072, `07c185b3bc58410183422f7ac13a37ddd330881b`, `12527742`, ideal |
| `c65.rom.910624` | C65 system ROM V0.9B.910624 (C64DX) | optional | no | `910624`, 131072, `fcc21fe6efdb38fce85c2550cd50b6bd5b662897`, `f5afa76a`, ideal |
| `c65.rom.910523` | C65 system ROM V0.9B.910523 (C64DX) | optional | no | `910523`, 131072, `e453a8e7e5b95de65a70952e9d48012191e1b3e7`, `e8235dd4`, ideal |
| `c65.rom.910429` | C65 system ROM V0.9B.910429 (C64DX) | optional | no | `910429`, 131072, `c3b05665684f74adbe33052a2d10170a1063ee7d`, `b025805c`, ideal |
| `c65.rom.910111` | C65 system ROM V0.9.910111 (C65, 390488-01) | optional | no | `910111`, 131072, `71c05f098eff29d306b0170e2c1cdeadb1a5f206`, `c5d8d32e`, ideal |
| `c65.rom.6ep1` | C65 system ROM AER.6EP1 (C65, 1990, 64K) | optional | no | `6ep1`, 65536, `0d88fc439076e279f379c502b45ca6ebf543f6bc`, `c4562120`, ideal |
| `c65.1541ii` | 1541-II DOS ROM | optional | no | `251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `c65.1581` | 1581 DOS ROM | optional | no | `318045-02`, 32768, `01228eae6f066bd9b7b2b6a7fa3f667e41dad393`, `a9011b84`, ideal |

## MEGA65 (`mega65`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mega65.rom.open` | MEGA65 Open ROMs | **required** | yes | `mega65_orfont.rom`, 131072, `0be99b0a499b52856c67caa8b6ad0f189edcfee3`, `349ee15e`, ideal<br>`mega65.rom (PXLfont)`, 131072, `bbdfca752a6e7b81fbbf70c5555444d82fad8af7`, `3a34e806`, ideal<br>`mega65.rom of 23.08.2021`, 131072, `caee5a94479704b3aee6369f7f4469198a136df2`, `80d77586`, ideal |
| `mega65.rom.920413` | MEGA65 ROM 920413 | optional | no | `920413.bin`, 131072, `4214ba4615a6ad852ddfc48b51a1d0ceca34a622`, `967a5200`, ideal |
| `mega65.1541ii` | 1541-II DOS ROM | optional | no | `251968-03`, 16384, `d3b78c3dbac55f5199f33f3fe0036439811f7fb3`, `899fa3c5`, ideal |
| `mega65.1581` | 1581 DOS ROM | optional | no | `318045-02`, 32768, `01228eae6f066bd9b7b2b6a7fa3f667e41dad393`, `a9011b84`, ideal |

## Atari TT030 (`atari030`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atarist.keyboard` | Atari ST keyboard | optional | no | `keyboard.u1`, 4096, `1102f20d38f333234041c13687d82528b7cde2e1`, `0296915d`, ideal |
| `atari030.etos512us.img` | EmuTOS 1.4 (free), 512K, English (US) | optional | yes | `etos512us.img`, 524288, `7d28ee58f00854954073198983572e6921b87a21`, `b7e04d9f`, ideal |
| `atari030.etos512uk.img` | EmuTOS 1.4 (free), 512K, English (UK) | optional | yes | `etos512uk.img`, 524288, `56217918c60079059ea569d1d79d9dea69216d74`, `8efef32b`, ideal |
| `atari030.etos512de.img` | EmuTOS 1.4 (free), 512K, German | optional | yes | `etos512de.img`, 524288, `0a65f49d98896ad3e769be5f038a8d3086c00316`, `f6d0bc08`, ideal |
| `atari030.etos512fr.img` | EmuTOS 1.4 (free), 512K, French | optional | yes | `etos512fr.img`, 524288, `44a1444ccd2d4920af2e142dc28a36b02a424bda`, `5b3cc62e`, ideal |
| `atari030.etos512se.img` | EmuTOS 1.4 (free), 512K, Swedish | optional | yes | `etos512se.img`, 524288, `bd8c4d3d166bdaaba44b87f5594d7faedac10776`, `e504b66c`, ideal |
| `atari030.etos512sg.img` | EmuTOS 1.4 (free), 512K, Swiss German | optional | yes | `etos512sg.img`, 524288, `de5da1564eca64152f7703bfdba48af79e1798af`, `77041ec6`, ideal |
| `atari030.etos512es.img` | EmuTOS 1.4 (free), 512K, Spanish | optional | yes | `etos512es.img`, 524288, `09f42f4d584de9f49ad065fbcbeab5ca8d1990b1`, `1b6c6a08`, ideal |
| `atari030.etos512nl.img` | EmuTOS 1.4 (free), 512K, Dutch | optional | yes | `etos512nl.img`, 524288, `ddc6014792d6be4f764be5c484430195b9635dcb`, `9a7a55da`, ideal |
| `atari030.etos512it.img` | EmuTOS 1.4 (free), 512K, Italian | optional | yes | `etos512it.img`, 524288, `9826a04979c1d36407383b4b97714d636d663acd`, `8f2125f8`, ideal |
| `atari030.tos306.bin` | Atari TOS 3.06, English (US) | optional | no | `tos306.bin`, 524288, `b15948786278e1f2abc4effbb6d40786620acbe8`, `e65adbd7`, ideal |
| `atari030.tos306uk.bin` | Atari TOS 3.06, English (UK) | optional | no | `tos306uk.bin`, 524288, `6325bdfd83f1b4d3afddb2b470a19428ca79478b`, `75dda215`, ideal |
| `atari030.tos306de.bin` | Atari TOS 3.06, German | optional | no | `tos306de.bin`, 524288, `80af04499d1c3b8551fc4d72142ff02c2182e64a`, `4fcbb59d`, ideal |
| `atari030.tos306fr.bin` | Atari TOS 3.06, French | optional | no | `tos306fr.bin`, 524288, `6bb19874e1e97dba17215d4f84b992c224a81b95`, `1945511c`, ideal |
| `atari030.tos306pl.bin` | Atari TOS 3.06, Polish | optional | no | `tos306pl.bin`, 524288, `d122b8ceb202b52754ff0d442b1c81f8b4de3436`, `4f2404bc`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## Atari Falcon030 (`falcon030`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atarist.keyboard` | Atari ST keyboard | optional | no | `keyboard.u1`, 4096, `1102f20d38f333234041c13687d82528b7cde2e1`, `0296915d`, ideal |
| `atari030.etos512us.img` | EmuTOS 1.4 (free), 512K, English (US) | optional | yes | `etos512us.img`, 524288, `7d28ee58f00854954073198983572e6921b87a21`, `b7e04d9f`, ideal |
| `atari030.etos512uk.img` | EmuTOS 1.4 (free), 512K, English (UK) | optional | yes | `etos512uk.img`, 524288, `56217918c60079059ea569d1d79d9dea69216d74`, `8efef32b`, ideal |
| `atari030.etos512de.img` | EmuTOS 1.4 (free), 512K, German | optional | yes | `etos512de.img`, 524288, `0a65f49d98896ad3e769be5f038a8d3086c00316`, `f6d0bc08`, ideal |
| `atari030.etos512fr.img` | EmuTOS 1.4 (free), 512K, French | optional | yes | `etos512fr.img`, 524288, `44a1444ccd2d4920af2e142dc28a36b02a424bda`, `5b3cc62e`, ideal |
| `atari030.etos512se.img` | EmuTOS 1.4 (free), 512K, Swedish | optional | yes | `etos512se.img`, 524288, `bd8c4d3d166bdaaba44b87f5594d7faedac10776`, `e504b66c`, ideal |
| `atari030.etos512sg.img` | EmuTOS 1.4 (free), 512K, Swiss German | optional | yes | `etos512sg.img`, 524288, `de5da1564eca64152f7703bfdba48af79e1798af`, `77041ec6`, ideal |
| `atari030.etos512es.img` | EmuTOS 1.4 (free), 512K, Spanish | optional | yes | `etos512es.img`, 524288, `09f42f4d584de9f49ad065fbcbeab5ca8d1990b1`, `1b6c6a08`, ideal |
| `atari030.etos512nl.img` | EmuTOS 1.4 (free), 512K, Dutch | optional | yes | `etos512nl.img`, 524288, `ddc6014792d6be4f764be5c484430195b9635dcb`, `9a7a55da`, ideal |
| `atari030.etos512it.img` | EmuTOS 1.4 (free), 512K, Italian | optional | yes | `etos512it.img`, 524288, `9826a04979c1d36407383b4b97714d636d663acd`, `8f2125f8`, ideal |
| `falcon030.tos400.bin` | Atari TOS 4.00 | optional | no | `tos400.bin`, 524288, `aed6e21226544a5b5ea4eaa0fad4d4c31767cbe9`, `4fcf2471`, ideal |
| `falcon030.tos401.bin` | Atari TOS 4.01 | optional | no | `tos401.bin`, 524288, `7157f6a8aff275cfbb5ea6aa8e788dda8a977e56`, `4a1f42af`, ideal |
| `falcon030.tos402.bin` | Atari TOS 4.02 | optional | no | `tos402.bin`, 524288, `75de588f6bbc630fa9c814f738195da23b972cc6`, `63f82f23`, ideal |
| `falcon030.tos404.bin` | Atari TOS 4.04 | optional | no | `tos404.bin`, 524288, `27dcdb31b0951af99023b2fb8c370d8447ba6ebc`, `028b561d`, ideal |
| `midi.mt32_control` | Roland MT-32 program ROM | optional | no | `1.07`, 65536, `b083518fffb7f66b03c23b7eb4f868e62dc5a987`, `a7c1531b`, ideal<br>`1.06`, 65536, `a553481f4e2794c10cfe597fef154eef0d8257de`, `d63319e8`, acceptable<br>`1.05`, 65536, `e17a3a6d265bf1fa150312061134293d2b58288c`, `e6bb2b77`, acceptable<br>`1.04`, 65536, `5a5cb5a77d7d55ee69657c2f870416daed52dea7`, `4c91fa96`, acceptable<br>`Blue Ridge`, 65536, `7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92`, `627b9a51`, acceptable<br>`2.03`, 131072, `5837064c9df4741a55f7c4d8787ac158dff2d3ce`, acceptable<br>`2.04`, 131072, `2c16432b6c73dd2a3947cba950a0f4c19d6180eb`, `59a49d5c`, acceptable<br>`2.06`, 131072, `2869cf4c235d671668cfcb62415e2ce8323ad4ed`, `94815415`, acceptable<br>`2.07`, 131072, `47b52adefedaec475c925e54340e37673c11707c`, `a016b607`, acceptable |
| `midi.mt32_pcm` | Roland MT-32 sample ROM | optional | no | `MT-32`, 524288, `f6b1eebc4b2d200ec6d3d21d51325d5b48c60252`, `573e31cc`, ideal |
| `midi.cm32l_control` | Roland CM-32L program ROM | optional | no | `1.02`, 65536, `a439fbb390da38cada95a7cbb1d6ca199cd66ef8`, `b998047e`, ideal<br>`1.00`, 65536, `73683d585cd6948cc19547942ca0e14a0319456d`, `ee62022f`, acceptable |
| `midi.cm32l_pcm` | Roland CM-32L sample ROM | optional | no | `CM-32L`, 1048576, `289cc298ad532b702461bfc738009d9ebe8025ea`, `4b961eba`, ideal |

## KIM-1 (`kim1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `kim1.6530_002` | 6530-002: the keypad and display monitor | **required** | no | `6530-002`, 1024, `054f7f6989af3a59462ffb0372b6f56f307b5362`, `2b08e923`, ideal |
| `kim1.6530_003` | 6530-003: the cassette routines | **required** | no | `6530-003`, 1024, `60b6e48f35fe4899e29166641bac3e81e3b9d220`, `a2a56502`, ideal |

## SYM-1 (`sym1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sym1.mon11` | SUPERMON 1.1 | **required** | no | `SUPERMON 1.1`, 4096, `cebdf815105592658cfb7af262f2101d2aeab786`, `7a4b1e12`, ideal |
| `sym1.mon10` | SUPERMON 1.0 | optional | no | `SUPERMON 1.0`, 4096, `6ac52c54adb7a086d51bc7f6d55dd30ab3a0a331`, `97928583`, ideal |
| `sym1.bas_c000` | BASIC, C000 | optional | no | `BASIC, C000`, 4096, `7447a5e229140cbbde4cf90886966a5d93aa24e1`, `c168fe70`, ideal |
| `sym1.bas_d000` | BASIC, D000 | optional | no | `BASIC, D000`, 4096, `240301bf8bb8ddb99b65a585f17895e1ad872631`, `8375a978`, ideal |
| `sym1.rae_b000` | RAE-1, B000 | optional | no | `RAE-1, B000`, 4096, `6f2f10649b54f54217bb35c8c453b5d05434bd86`, `f6429326`, ideal |
| `sym1.rae_e000` | RAE-1, E000 | optional | no | `RAE-1, E000`, 4096, `c7dd812962c2e2edd2faa7055e9cce4e769c0388`, `2255444b`, ideal |

## AIM 65 (`aim65`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `aim65.mon_e000` | Monitor, Z23 | **required** | no | `Monitor, Z23`, 4096, `78e38601edf6bfc787b58750555a636b0cf74c5c`, `90e44afe`, ideal |
| `aim65.mon_f000` | Monitor, Z22 | **required** | no | `Monitor, Z22`, 4096, `e5b5ddd4cd43cce073a718ee4ba5221f2bc84eaf`, `d01914b0`, ideal |
| `aim65.pc100_f000` | Siemens PC100 monitor, Z22 | optional | no | `Siemens PC100 monitor, Z22`, 4096, `3b9bee24a00cf23b7b50cee97ccc12e3fa9da1ea`, `aa07742a`, ideal |
| `aim65.basic_b000` | BASIC 1.1, Z26 | optional | no | `BASIC 1.1, Z26`, 4096, `f5ce0126cb594a565e730973fd140d03c298cefa`, `36a61f39`, ideal |
| `aim65.basic_c000` | BASIC 1.1, Z25 | optional | no | `BASIC 1.1, Z25`, 4096, `4bbdb28d332429825adea0266ed9192786d9e392`, `d7b42d2a`, ideal |
| `aim65.assembler` | Assembler, Z24 | optional | no | `Assembler, Z24`, 4096, `483e92b57d64be51643a9f6490521a8572aa2f68`, `0878b399`, ideal |
| `aim65.forth_b000` | FORTH 1.3, Z26 | optional | no | `FORTH 1.3, Z26`, 4096, `42a2e8c86829a2fe48090e6665ff9fe25b12b070`, `a80ad472`, ideal |
| `aim65.forth_c000` | FORTH 1.3, Z25 | optional | no | `FORTH 1.3, Z25`, 4096, `dd2a1613e435c833634100cf4a22c6cff70c7a26`, `0671d019`, ideal |
| `aim65.pl65_b000` | PL/65 1.0, Z26 | optional | no | `PL/65 1.0, Z26`, 4096, `6df5e3125bebefac80d51d9337555f54bdf0d8ea`, `2ac71abd`, ideal |
| `aim65.pl65_c000` | PL/65 1.0, Z25 | optional | no | `PL/65 1.0, Z25`, 4096, `e937c54ed109401f796640cd45b27dfefb76667e`, `76dcf864`, ideal |
| `aim65.pascal_b000` | Instant Pascal 1.0, Z26 | optional | no | `Instant Pascal 1.0, Z26`, 4096, `fd4c28675920d464ca3e97578c2fd9536299bf44`, `ae41b361`, ideal |
| `aim65.pascal_4000` | Instant Pascal 1.0, Z12 | optional | no | `Instant Pascal 1.0, Z12`, 4096, `a0c08648af48d766e53b04cc04bbfa3502b85beb`, `e83786c7`, ideal |
| `aim65.pascal_5000` | Instant Pascal 1.0, Z13 | optional | no | `Instant Pascal 1.0, Z13`, 4096, `fd9e549d8c3e14ec1ba22e87260b65d38f9a3be5`, `32d6e231`, ideal |
| `aim65.pascal_6000` | Instant Pascal 1.0, Z14 | optional | no | `Instant Pascal 1.0, Z14`, 4096, `9b5737625a54b041dfd432fff3dafef6e80ce640`, `a703a2c3`, ideal |
| `aim65.pascal_7000` | Instant Pascal 1.0, Z15 | optional | no | `Instant Pascal 1.0, Z15`, 4096, `68fd30893e05d1ea7f0a0cf497470506e8b94cbe`, `05bd6507`, ideal |

## MK14 (`mk14`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mk14.scios2` | SCIOS V2 monitor | **required** | no | `V2`, 512, `802dc637ce5391a2a6627f76f919b12a869b56ef`, `8b667daa`, ideal |
| `mk14.scios1` | SCIOS V1 monitor | optional | no | `V1`, 512, `795829a2025e24d87a413e245d72a284f872e0db`, `3d2477e7`, ideal |
| `mk14.characters` | The VDU's character generator (DM8678CAB) | optional | no | `DM8678CAB`, 512, `30d2dd9658823cdc2b2f6ef37f5a05d6f3e0db76`, `8da502e7`, ideal |

## TEC-1 (`tec1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tec1.mon1b` | MON-1B | **required** | no | `MON-1B`, 2048, `2cec14a24fae769f22f6598b5a63fc79d90db394`, `6088811d`, ideal |
| `tec1.mon1` | MON-1 | optional | no | `MON-1`, 2048, `5c810885a3f0d03c54aea74aaaa8fae8a2fd9ad4`, `5d379e6c`, ideal |
| `tec1.mon1a` | MON-1A | optional | no | `MON-1A`, 2048, `18aabc68d473206b7fc4e365c6b57a4e218482c3`, `b3390c36`, ideal |
| `tec1.mon2` | MON-2 | optional | no | `MON-2`, 2048, `7659add30ca22b15a03d1cbac0892a5c25e47ecd`, `082fd7e7`, ideal |
| `tec1.jmon` | JMON (TEC-1A) | optional | no | `JMON`, 2048, `701588ec5640d633d90d94b2ccd6f65422e19a70`, `202c47a2`, ideal |
| `tec1.utilities` | JMON's utilities (TEC-1A) | optional | no | `JMON's utilities`, 2048, `dc5b3ade66bb11c54430056966ed99cdd299d82b`, `7c19700d`, ideal |

## PMI-80 (`pmi80`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pmi80.monitor` | Monitor | **required** | no | `PMI-80 monitor`, 1024, `43153441070ed0572f33d2815635eb7bae878e38`, `b93f4407`, ideal |

## Fairchild Channel F (`channelf`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `channelf.sl31253` | Channel F ROM 1 (SL31253), Hockey and Tennis | **required** | no | `SL31253`, 1024, `81193965a374d77b99b4743d317824b53c3e3c78`, `04694ed9`, ideal |
| `channelf.sl31254` | Channel F ROM 2 (SL31254) | **required** | no | `SL31254`, 1024, `8f70d1b74483ba3a37e86cf16c849d601a8c3d2c`, `9c047ba3`, ideal |
| `channelf.sl90025` | Channel F II ROM 1 (SL90025) | optional | no | `SL90025`, 1024, `759e2ed31fbde4a2d8daf8b9f3e0dffebc90dae2`, `015c1e38`, ideal |

## Elektor TV Games Computer (`tvgc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tvgc.monitor` | TV Games Computer monitor | **required** | no | `Elektor TV Games Computer`, 2048, `6823b5a22582344016415f2a37f9f3a2dc75d2a7`, `e6ef1ee1`, ideal |

## Mattel Intellivision (`intellivision`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `intv.exec` | Intellivision EXEC | **required** | no | `RO-3-9502-011 and RO-3-9504-021`, 8192, `5a65b922b562cb1f57dab51b73151283f0e20c7a`, `cbce86f7`, ideal |
| `intv.grom` | Intellivision graphics ROM | **required** | no | `RO-3-9503-003`, 2048, `f9608bb4ad1cfe3640d02844c7ad8e0bcd974917`, `683a4158`, ideal |
| `intv.exec_sears` | Sears Super Video Arcade EXEC | optional | no | `Sears EXEC`, 8192, `834339de056d42a35571cae7fd5b04d1344001e9`, `ea552a22`, ideal |
| `intv.exec2` | Intellivision II EXEC | optional | no | `RO-3-9506-010`, 8704, `fb821a643b7714ed4c812553cd3f668766fd44ab`, `dd7e1237`, ideal |
| `intv.voice` | Intellivoice (SP0256-012) | optional | no | `SP0256-012`, 2048, `618563e512ff5665183664f52270fa9606c9d289`, `0de7579d`, ideal |
| `intv.ecs20` | Entertainment Computer System, 2000h | optional | no | `ecs_rom.20`, 8192, `083a3e7405b8f8b4b8a5003ca9c31b8d824b535c`, `5f9d05e5`, ideal |
| `intv.ecs70` | Entertainment Computer System, 7000h | optional | no | `ecs_rom.70`, 8192, `eda44a8476fdada1ae90fba0d0287611e2efa074`, `46bb1f48`, ideal |
| `intv.ecse0` | Entertainment Computer System, E000h | optional | no | `ecs_rom.e0`, 8192, `b3c14955f56c57e6f0d8fbb695771946cfcf6582`, `c2ebcd90`, ideal |

## Unisonic Champion 2711 (`champion2711`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `champion2711.exec` | Champion 2711 program (9501-01009) | **required** | no | `9501-01009`, 4096, `f4d126d3462ad351da4b75d76c75942d5a6f27ef`, `49a0bd8f`, ideal |
| `champion2711.charset` | AY-3-8800-1 character set | **required** | no | `AY-3-8800-1, drawn by hand`, 512, `60ef45d51d102cd3af78787008d9aed848137bee`, `d9f11d2b`, ideal |

## Atari 5200 (`atari5200`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atari5200.os` | 5200 ROM | optional | no | `5200 ROM (CO19156)`, 2048, `6ad7a1e8c9fad486fbec9498cb48bf5bc3adc530`, `4248d3e3`, ideal |
| `atari5200.os_a` | 5200 ROM, the model with two sockets | optional | no | `5200 ROM (CO19156A)`, 2048, `1d2a3f00109d75d2d79fecb565775eb95b7d04d5`, `c2ba2613`, ideal |
| `atari5200.altirra_os` | AltirraOS (5200) | **required** | yes | `AltirraOS for the 5200`, 2048, `4d39662841c2045bd050c52bb44429b221ba9d6b`, `fdb1fe1f`, acceptable |

## ColecoVision (`coleco`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `coleco.bios` | ColecoVision ROM | **required** | no | `ColecoVision ROM`, 8192, `45bedc4cbdeac66c7df59e9e599195c778d86a92`, `3aa93ef3`, ideal |
| `coleco.bios_pal` | European ColecoVision ROM | optional | no | `European ColecoVision ROM`, 8192, `160077afb139943725c634d6539898db59f33657`, `d393c0cc`, ideal |
| `coleco.bios_splice` | Splice Vision ROM | optional | no | `Splice Vision ROM`, 8192, `faffd3f2a42d38e13638c2d69d8e06f83de267c7`, ideal |
| `coleco.bios_onyx` | Onyx ROM | optional | no | `Onyx ROM`, 8192, `f44263221e330b2590dffc1a6f43ed2591fe19be`, `011c32e7`, ideal |
| `coleco.bios_dina` | Dina ROM | optional | no | `Dina ROM`, 16384, `96aecec3712c94517103d894405bc98a7dafa440`, `4999abc6`, ideal |

## Magnavox Odyssey 2 and Philips Videopac (`odyssey2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `odyssey2.bios` | Magnavox Odyssey 2 BIOS | **required** | no | `Magnavox Odyssey 2`, 1024, `b2e1955d957a475de2411770452eff4ea19f4cee`, `8016a315`, ideal |
| `odyssey2.bios_c52` | Philips Videopac C52 BIOS | **required** | no | `Philips Videopac C52`, 1024, `a6120aed50831c9c0d95dbdf707820f601d9452e`, `a318e8d6`, ideal |
| `odyssey2.bios_g7400` | Philips Videopac+ G7400 BIOS | **required** | no | `Philips Videopac+ G7400`, 1024, `5130243429b40b01a14e1304d0394b8459a6fbae`, `e20a9f41`, ideal |
| `odyssey2.bios_jo7400` | Brandt Jopac JO7400 BIOS | **required** | no | `Brandt Jopac JO7400`, 1024, `54b8d2c1317628de51a85fc1c424423a986775e4`, `11647ca5`, ideal |
| `odyssey2.bios_odyssey3` | Magnavox Odyssey 3 Command Center BIOS | **required** | no | `Magnavox Odyssey 3 Command Center`, 1024, `0a38c5f2cea929d2fe0a23e5e1a60de9155815dc`, `e2b23324`, ideal |
| `odyssey2.charset` | Videopac+ EF9340 character set | optional | no | `Videopac+ EF9340 character set`, 2560, `f8e3892234da6626eb4302e171179ada5a51fca8`, `8de85988`, ideal |
| `odyssey2.voice` | The Voice's SP0256B-019 | optional | no | `The Voice's SP0256B-019`, 2048, `49f5326ad45392dc96c89d1d4e089a20bd21e609`, `4bb43724`, ideal |
| `odyssey2.voice_words` | The Voice's speech ROM (SPR128-003) | optional | no | `The Voice's speech ROM (SPR128-003)`, 16384, `0f31f46bc02e9272885779a6dd7102c78b18895b`, `509367b5`, ideal |
| `odyssey2.voice_sid` | Sid the Spellbinder's speech ROM (SPR128-004) | optional | no | `Sid the Spellbinder's speech ROM (SPR128-004)`, 16384, `37f33d79ffd1739d7c2f226b010a1eac28d74ca0`, `e79dfb75`, ideal |
| `odyssey2.chess` | Chess module C7010, the console's side | optional | no | `Chess module C7010, the console's side`, 2048, `7162359313f66fe759bdd8a34755a5f62f3cadfb`, `77066338`, ideal |
| `odyssey2.chess_nsc800` | Chess module C7010, the NSC800's ROM | optional | no | `Chess module C7010, the NSC800's ROM`, 8192, `fff3e6449a0e82e8e4ff45e5830c98fc38a8848e`, `45080245`, ideal |
| `odyssey2.c7420` | Home Computer Module C7420, the console's side | optional | no | `Home Computer Module C7420, the console's side`, 2048, `60dfc1eea93c25f30d25e549f32f837e22735224`, `8e824b98`, ideal |
| `odyssey2.c7420_basic` | Home Computer Module C7420, Microsoft BASIC | optional | no | `Home Computer Module C7420, Microsoft BASIC`, 16384, `24c334ba4321f3dd30ac659d35e43f74283ad93b`, `939f0e4c`, ideal |

## RCA Studio II (`studio2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `studio2.ic11` | Studio II ROM 1 (84932) | **required** | no | `84932`, 512, `4b6d21cde59712ecb5941ff63d8eb161420b0aac`, `283b7e65`, ideal |
| `studio2.ic12` | Studio II ROM 2 (84933) | **required** | no | `84933`, 512, `023517f67af61790e6916b6c4dbe2d9dc07ae3ff`, `a396b77c`, ideal |
| `studio2.ic13` | Studio II ROM 3 (85456), games | **required** | no | `85456`, 512, `d489f41f1125c76cc8ed9defa82a877ae014ef21`, `d25cf97f`, ideal |
| `studio2.ic14` | Studio II ROM 4 (85457), games | **required** | no | `85457`, 512, `085832f29e0d2a387c75463d66c54fb6c1e9e72c`, `74aa724f`, ideal |
| `visicom.rom` | Visicom COM-100 ROM | optional | no | `Visicom COM-100`, 2048, `a0a8be23f70621a2bd8010b1134e8a0019075bf1`, `23d22074`, ideal |
| `mpt02.ic13` | MPT-02 ROM 1 (86676) | optional | no | `86676`, 1024, `e1881ab4d67a5d735dd2c8d7e924e41df6f2aeec`, `a7d0dd3b`, ideal |
| `mpt02.ic14` | MPT-02 ROM 2 (86677B), games | optional | no | `86677B`, 1024, `37e02089d611db10bad070d89c8801de41521189`, `82a2d29e`, ideal |
| `mpt02.ic12` | MPT-02 ROM 3 (87201), games | optional | no | `87201`, 1024, `b67612d98231485fce55d604915abd19b6d64eac`, `8006a1e3`, ideal |

## VTech Game Machine (`gamemachine`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gamemachine.gamemach` | The Game Machine: program | **required** | no | `MK14154N 2001`, 2048, `73d84e59952b751c76dff8bf259b98e1f9136b41`, `6d524c32`, ideal |
| `gamemachine.v4in1eg` | 4 in 1 Electronic Games: program | optional | no | `MK14336N 2011`, 2048, `8bceff44d80a5d3c1ef6f80a79d03f4083edc280`, `1846a033`, ideal |

## TMS1000 handheld games (`tms1000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tms1000.simon` | Simon: program | **required** | no | `tms1000.u1`, 1024, `35dddb018a8a2b31f377ab49c1f0cb76951b81c0`, `9961719d`, ideal<br>`mp3300, revision F`, 1024, `45960e4242a08495f2a99fc5d44728eabd93cd9f`, `b9fcf93a`, acceptable |
| `tms1000.ssimon` | Super Simon: program | optional | no | `mp3476`, 2048, `cbd0bcfc11a534aa0be5d011584cdcac58ff437a`, `98200571`, ideal |
| `tms1000.merlin` | Merlin: program | optional | no | `mp3404a`, 2048, `76ca3605d3fde1df62f79b9bb1f534c2a2ae0229`, `7515a75d`, ideal |
| `tms1000.merlin.outputs` | Merlin: output array | optional | no | `tms1100_merlin_output.pla`, 365, `12bd58e4d6676eb8c7059ef53598279e4f1a32ea`, `3921b074`, ideal |
| `tms1000.mmerlin` | Master Merlin: program | optional | no | `mp7351`, 4096, `242c1278ddfe92c28fd7cd87300e48e7a4827831`, `0f7a4c83`, ideal |
| `tms1000.mmerlin.outputs` | Master Merlin: output array | optional | no | `tms1400_mmerlin_output.pla`, 557, `f2afc52df700daa0eb7356c7876af9b2966f971b`, `fd3dcd93`, ideal |
| `tms1000.copycat` | Copy Cat: program | optional | no | `mp0919`, 1024, `16daadb8dbf53aaab8a71833017b4a578d035d6d`, `92a21299`, ideal |
| `tms1000.copycat.outputs` | Copy Cat: output array | optional | no | `tms1000_copycat_output.pla`, 365, `ac1a003eab3f69e09e9050cb24ea17211e0523fe`, `b1d0c96d`, ideal |
| `tms1000.comp4` | Comp IV: program | optional | no | `tmc0904nl_cp0904a`, 1024, `738e109b38c97804b4ec52bed80b00a8634ad453`, `6233ee1b`, ideal |
| `tms1000.comp4.outputs` | Comp IV: output array | optional | no | `tms0980_comp4_output.pla`, 352, `459b92ad62421932df61b7e3965f1821f9636a2c`, `144ce2d5`, ideal |
| `tms1000.comp4.instructions` | Comp IV: instruction array | optional | no | `tms0970_common2_instr.pla`, 782, `dfc280f6d0a5828d1bb14fcd59ac29caf2c2d981`, `e038fc44`, ideal |
| `tms1000.comp4.micro` | Comp IV: micro-instruction array | optional | no | `tms0970_comp4_micro.pla`, 860, `25484e18f6a07f7cdb21a07220e2f2a82fadfe7b`, `ee9d7d9e`, ideal |
| `tms1000.comp4.segments` | Comp IV: segment array | optional | no | `tms0980_comp4_segment.pla`, 157, `311be3f95a97936b6d1a4dcfa7746da26318ce54`, `73426b07`, ideal |
| `tms1000.amaztron` | Amaze-A-Tron: program | optional | no | `mp3405`, 2048, `17772681271b59280687492f37fa0859998f041d`, `9cbc0009`, ideal |
| `tms1000.amaztron.outputs` | Amaze-A-Tron: output array | optional | no | `tms1100_amaztron_output.pla`, 365, `3c256a3db4f0aa9d93cf78124db39f4cbdc57e4a`, `f3875384`, ideal |
| `tms1000.cqback` | Electronic Quarterback: program | optional | no | `mp3415.u4`, 2048, `9b5cf5adaf9132ced87f611ae8c3148b9b62ba89`, `65ebdabf`, ideal |
| `tms1000.cqback.outputs` | Electronic Quarterback: output array | optional | no | `tms1100_cqback_output.pla`, 365, `593b6b7de981a28d1b4a33336b39df92d02ed4f4`, `c6dcbfd0`, ideal |
| `tms1000.h2hfootb` | Head to Head Football: program | optional | no | `mp3460.u3`, 2048, `5052e706f992c6c4bada1fa7769589eec3df6471`, `3a4e53a8`, ideal |
| `tms1000.h2hfootb.outputs` | Head to Head Football: output array | optional | no | `tms1100_h2hfootb_output.pla`, 365, `16bd6fc8e3cd16d5f8fd32d0c74e67de77f5487e`, `c8d85873`, ideal |
| `tms1000.bankshot` | Bank Shot: program | optional | no | `mp7313`, 4096, `a8730dc8a282ffaa3d89e675f371d43eb39f39b4`, `7a5016a9`, ideal |
| `tms1000.bankshot.outputs` | Bank Shot: output array | optional | no | `tms1400_bankshot_output.pla`, 557, `f791fa98259fc10c393ff1961d4c93040f1a2932`, `7539283b`, ideal |
| `tms1000.splitsec` | Split Second: program | optional | no | `mp7314`, 4096, `f0fc1f56a829252185592a2508740354c50bedf8`, `e94b2098`, ideal |
| `tms1000.splitsec.outputs` | Split Second: output array | optional | no | `tms1400_splitsec_output.pla`, 557, `f791fa98259fc10c393ff1961d4c93040f1a2932`, `7539283b`, ideal |
| `tms1000.h2hbaskb` | Head to Head Basketball: program | optional | no | `mp3320a`, 1024, `14a765e42a39f8d3a465c990e09dd651e595a1c5`, `39a63f43`, ideal |
| `tms1000.h2hbaskb.outputs` | Head to Head Basketball: output array | optional | no | `tms1000_h2hbaskb_output.pla`, 365, `96303eb22375129b0dfbfcd823c8ca5b919511bc`, `9d1a91e1`, ideal |
| `tms1000.h2hhockey` | Head to Head Hockey: program | optional | no | `mp3321a`, 1024, `ed740c98ce96ad70ee5237eccae1f54a75ad8100`, `e974e604`, ideal |
| `tms1000.h2hhockey.outputs` | Head to Head Hockey: output array | optional | no | `tms1000_h2hhockey_output.pla`, 365, `96303eb22375129b0dfbfcd823c8ca5b919511bc`, `9d1a91e1`, ideal |
| `tms1000.h2hbaseb` | Head to Head Baseball: program | optional | no | `mp1525`, 2048, `2cc9f35f077c1209c46d16ec853af87e4725c2fd`, `b5d6bf9b`, ideal |
| `tms1000.h2hbaseb.outputs` | Head to Head Baseball: output array | optional | no | `tms1100_h2hbaseb_output.pla`, 365, `6ab4a7c52e6010b7c7158463cb499973e52ff556`, `cb3d7e38`, ideal |
| `tms1000.tc4` | Total Control 4: program | optional | no | `mp7334`, 4096, `a9ae342d7ff8dae1dedcd1e4984bcfae68586581`, `923f3821`, ideal |
| `tms1000.tc4.outputs` | Total Control 4: output array | optional | no | `tms1400_tc4_output.pla`, 557, `f83bf5faa5b3cb51f87adc1639b00d6f9a71ad19`, `3b908725`, ideal |
| `tms1000.esoccer` | Electronic Soccer: program | optional | no | `mp0158.ic1`, 1024, `5f6881f8247094abf8cffb17f6e6586e94cff38c`, `ae4581ea`, ideal |
| `tms1000.esoccer.outputs` | Electronic Soccer: output array | optional | no | `tms1000_esoccer_output.pla`, 365, `99d07902126b5a1c1abf43340f30d3390da5fa92`, `c6eeabbd`, ideal |
| `tms1000.ebball` | Electronic Baseball: program | optional | no | `mp0914`, 1024, `b2fe4b3ca72d6b4c9bfa84d67f64afdc215e7178`, `3c6fb05b`, ideal |
| `tms1000.ebball.outputs` | Electronic Baseball: output array | optional | no | `tms1000_ebball_output.pla`, 365, `8d73ee35444299595961225528b153e3a5fe66bf`, `062bf5bb`, ideal |
| `tms1000.ebball2` | Electronic Baseball 2: program | optional | no | `mp0923`, 1024, `a294ce7614b2cdb01c754a7a50d60d807e3f0939`, `077acfe2`, ideal |
| `tms1000.ebball2.outputs` | Electronic Baseball 2: output array | optional | no | `tms1000_ebball2_output.pla`, 365, `d69e590d288ef99293d86716498f3971528e30de`, `adcd73d1`, ideal |
| `tms1000.ebball3` | Electronic Baseball 3: program | optional | no | `6007_mp1204`, 2048, `9481ae244152187d85349d1a08e439e798182938`, `987a29ba`, ideal |
| `tms1000.ebball3.outputs` | Electronic Baseball 3: output array | optional | no | `tms1100_ebball3_output.pla`, 365, `6eae12503364cfb1f863df0e57970d3e766ec165`, `00db663b`, ideal |
| `tms1000.einvader` | Space Invader: program | optional | no | `mp1211`, 2048, `d7d54921dab22bb0c2956c896a5d5b56b6f64969`, `b6efbe8e`, ideal |
| `tms1000.einvader.outputs` | Space Invader: output array | optional | no | `tms1100_einvader_output.pla`, 365, `61cace1eb09244663de98d8fb04d9459b19668fd`, `490158e1`, ideal |
| `tms1000.raisedvl` | Raise the Devil: program | optional | no | `mp1221`, 2048, `214249406fcaf44efc6350022bd534e59ec69c88`, `782791cc`, ideal |
| `tms1000.raisedvl.outputs` | Raise the Devil: output array | optional | no | `tms1100_raisedvl_output.pla`, 365, `6eae12503364cfb1f863df0e57970d3e766ec165`, `00db663b`, ideal |
| `tms1000.f2pbball` | 2 Player Baseball: program | optional | no | `mp0154`, 1024, `b2de32e83ab447b22d6828f0081843f364040b01`, `c5b45ace`, ideal |
| `tms1000.f2pbball.outputs` | 2 Player Baseball: output array | optional | no | `tms1000_f2pbball_output.pla`, 365, `db969b22475f37f083c3594f5e4f5759048377b8`, `30c2f28f`, ideal |
| `tms1000.f3in1` | 3 in 1: Football, Basketball, Soccer: program | optional | no | `mp1185`, 2048, `2249890e3a259095193b4331ca88c29ccd81eefe`, `53f7b28d`, ideal |
| `tms1000.f3in1.outputs` | 3 in 1: Football, Basketball, Soccer: output array | optional | no | `tms1100_f3in1_output.pla`, 365, `f766397d84f038be96e83d40989195c98ddcb1d9`, `51d947bc`, ideal |
| `tms1000.cnfball` | Electronic Football (Conic): program | optional | no | `mp0170`, 1024, `fea6ae03c4ef329d825f8688e6854df15023d47e`, `50e8a44f`, ideal |
| `tms1000.cnfball.outputs` | Electronic Football (Conic): output array | optional | no | `tms1000_cnfball_output.pla`, 365, `b4cf450e4d895eddb67448aa69e4f18a5a84e033`, `0af52f64`, ideal |
| `tms1000.cnbaskb` | Electronic Basketball (Conic): program | optional | no | `mp0907`, 1024, `744ca60bb853a2785184042e747530a9e02488f8`, `35f84f0f`, ideal |
| `tms1000.cnbaskb.outputs` | Electronic Basketball (Conic): output array | optional | no | `tms1000_cnbaskb_output.pla`, 365, `8356112da71b351420a88d7e394e7d03e429368c`, `b4e28956`, ideal |
| `tms1000.tmvolleyb` | Volleyball: program | optional | no | `mp0159_tomy_volley`, 1024, `90f222d6a3bef7b27709ef2816c15867921a8d4c`, `0088b0cc`, ideal |
| `tms1000.tmvolleyb.outputs` | Volleyball: output array | optional | no | `tms1000_tmvolleyb_output.pla`, 365, `d90656a7884b37c7fd49989f8d38dd376b74557b`, `01af7efd`, ideal |
| `tms1000.ssports4` | Super Sports-4: program | optional | no | `mp1219`, 2048, `12a625a13bdb57b82b35c42b175d38756a1e2e04`, `865c06d6`, ideal |
| `tms1000.ssports4.outputs` | Super Sports-4: output array | optional | no | `tms1100_ssports4_output.bin`, 32, `3348edb697e996b5ab82be54076b9cd444e0f2b1`, `cd6f162f`, ideal |
| `tms1000.scruiser` | Space Cruiser and Strategy Football: program | optional | no | `mp1209`, 2048, `52beb30d8a5e4c85433db5722024f4011a07345b`, `a0280de4`, ideal |
| `tms1000.scruiser.outputs` | Space Cruiser and Strategy Football: output array | optional | no | `tms1100_scruiser_output.bin`, 32, `3348edb697e996b5ab82be54076b9cd444e0f2b1`, `cd6f162f`, ideal |
| `tms1000.playmaker` | Playmaker: Hockey, Soccer, Basketball: program | optional | no | `mp1215`, 2048, `33f6e2b86fae2fd9e4b0a4b8dc842c257ca3047d`, `bfc7b6c8`, ideal |
| `tms1000.playmaker.outputs` | Playmaker: Hockey, Soccer, Basketball: output array | optional | no | `tms1100_playmaker_output.pla`, 365, `4a9af9f3d18af504145690cb0f6444ff1aef26ca`, `0cd484d6`, ideal |
| `tms1000.dxfootb` | Deluxe Football with Instant Replay: program | optional | no | `mp7302`, 4096, `c1318fe5c8f2db021d7d1264fc70158944045fa3`, `a8077062`, ideal |
| `tms1000.dxfootb.outputs` | Deluxe Football with Instant Replay: output array | optional | no | `tms1400_dxfootb_output.pla`, 557, `8030e6dcd3878b58668c98cff36d93b764e1d67f`, `a1b3d2c0`, ideal |
| `tms1000.fingbowl` | Finger Bowl: program | optional | no | `mp1288`, 2048, `65efe9fb25f6a5e0a1319558388d84053e003e93`, `8eb489ad`, ideal |
| `tms1000.fingbowl.outputs` | Finger Bowl: output array | optional | no | `tms1100_fingbowl_output.bin`, 32, `777c06c1ebb7884a268385b0f9d6d064400ff757`, `b84a8afb`, ideal |
| `tms1000.t7in1ss` | 7 in 1 Sports Stadium: program | optional | no | `mp7304`, 4096, `fa10e60686af6828a61f05046abc3854ab49af95`, `2a1c8390`, ideal |
| `tms1000.t7in1ss.outputs` | 7 in 1 Sports Stadium: output array | optional | no | `tms1400_t7in1ss_output.pla`, 557, `bb7d58fa04e7606ccdf5b209e1b089948bdd1e7c`, `6b7660f7`, ideal |
| `tms1000.ebaskb2` | Basketball 2: program | optional | no | `6010_mp1218`, 2048, `c8a79d5aca7e37b637a4d152150acba9f41aad96`, `0089ede8`, ideal |
| `tms1000.ebaskb2.outputs` | Basketball 2: output array | optional | no | `tms1100_ebaskb2_output.pla`, 365, `5a9bb8e1d95a9f6919b05ff9471fa0a8014b8b81`, `c18103ae`, ideal |
| `tms1000.h2hboxing` | Head to Head Boxing: program | optional | no | `m34018`, 2048, `aa2735088d709fa8d9188c4fb7982a53e3a8c1bc`, `e26a11a3`, ideal |
| `tms1000.h2hboxing.outputs` | Head to Head Boxing: output array | optional | no | `tms1100_h2hboxing_output.pla`, 365, `31ee3f779270a23f05f9ad508283d2569ef069f1`, `ffb0e63d`, ideal |
| `tms1000.tcfball` | Championship Football: program | optional | no | `mp1193`, 2048, `bb6af47b42d989494f21475a73f072cddf58c99f`, `7d9f446f`, ideal |
| `tms1000.tcfball.outputs` | Championship Football: output array | optional | no | `tms1100_tcfball_output.pla`, 365, `df0e706c552bf74123aa65e71b0c9b4d33cddb2b`, `26b2996e`, ideal |
| `tms1000.starwbc` | Star Wars Electronic Battle Command: program | optional | no | `mp3438a`, 2048, `d1f39c69a543c128023ba11cc6228bacdfab04de`, `c12b7069`, ideal |
| `tms1000.starwbc.outputs` | Star Wars Electronic Battle Command: output array | optional | no | `tms1100_starwbc_output.pla`, 365, `06b60b207540e9b726439141acadea9aba718013`, `d358a76d`, ideal |
| `tms1000.lostreas` | Lost Treasure: program | optional | no | `m34038`, 2048, `ebbaa8b2f909f4300887aa2dbdb7185eedc75d3f`, `4c996f63`, ideal |
| `tms1000.lostreas.outputs` | Lost Treasure: output array | optional | no | `tms1100_lostreas_output.pla`, 365, `d25974e6901eb10c52cdda12e6d4a13e26745e6f`, `c62d850f`, ideal |
| `tms1000.cnsector` | Code Name: Sector: program | optional | no | `mp0905bnl_za0379`, 1024, `b37fef86bb2bceaf0ac8bb3745b4702d17366914`, `201036e9`, ideal |
| `tms1000.cnsector.outputs` | Code Name: Sector: output array | optional | no | `tms0980_cnsector_output.pla`, 352, `30c3c73cec194debdcb1dd01b4adfefaeddf9516`, `c8bfb9d2`, ideal |
| `tms1000.cnsector.instructions` | Code Name: Sector: instruction array | optional | no | `tms0970_common2_instr.pla`, 782, `dfc280f6d0a5828d1bb14fcd59ac29caf2c2d981`, `e038fc44`, ideal |
| `tms1000.cnsector.micro` | Code Name: Sector: micro-instruction array | optional | no | `tms0970_common3_micro.pla`, 860, `2653766f9fd74d41d44013bb6f54c0973a6080c9`, `059f5bb4`, ideal |
| `tms1000.cnsector.segments` | Code Name: Sector: segment array | optional | no | `tms0980_common2_segment.pla`, 157, `08bc4b597686a7aa8b2c9f43b85b62747ffd455b`, `c03cccd8`, ideal |
| `tms1000.elecdet` | Electronic Detective: program | optional | no | `mp6100a`, 4096, `240bdb44b7d67d3b13ebf75851635ac4b4ca2bfd`, `9522fb2d`, ideal |
| `tms1000.elecdet.outputs` | Electronic Detective: output array | optional | no | `tms0980_elecdet_output.pla`, 352, `e486802151a704c6273d4a8682c9c374d27d1e6d`, `5d12c24a`, ideal |
| `tms1000.elecdet.instructions` | Electronic Detective: instruction array | optional | no | `tms0980_common1_instr.pla`, 1246, `2d127d98028ec8ec6ea10c179c25e447b14ba4d0`, `42db9a38`, ideal |
| `tms1000.elecdet.micro` | Electronic Detective: micro-instruction array | optional | no | `tms0980_common1_micro.pla`, 1982, `d28ee59ded7f3b9dc3f0594a32a98391b6e9c961`, `3709014f`, ideal |
| `tms1000.elecdet.segments` | Electronic Detective: segment array | optional | no | `tms0980_common1_segment.pla`, 157, `72c56c58fde3fbb657d69647a9543b5f8fc74279`, `399aa481`, ideal |
| `tms1000.stopthief` | Stop Thief: program | optional | no | `mp6101b`, 4096, `481f8653064c142fe5d9314b750bcd73797b92b2`, `b9c9d64a`, ideal |
| `tms1000.stopthief.outputs` | Stop Thief: output array | optional | no | `tms0980_stopthief_output.pla`, 352, `dea6365f2e6b50a52f1a8f1d8417176b905d2bc9`, `680ca1c1`, ideal |
| `tms1000.stopthief.instructions` | Stop Thief: instruction array | optional | no | `tms0980_common1_instr.pla`, 1246, `2d127d98028ec8ec6ea10c179c25e447b14ba4d0`, `42db9a38`, ideal |
| `tms1000.stopthief.micro` | Stop Thief: micro-instruction array | optional | no | `tms0980_common1_micro.pla`, 1982, `d28ee59ded7f3b9dc3f0594a32a98391b6e9c961`, `3709014f`, ideal |
| `tms1000.stopthief.segments` | Stop Thief: segment array | optional | no | `tms0980_common1_segment.pla`, 157, `72c56c58fde3fbb657d69647a9543b5f8fc74279`, `399aa481`, ideal |
| `tms1000.arcmania` | Electronic Arcade Mania: program | optional | no | `m34078a`, 2048, `9780c9c1ba89300b1bbe72c47e5fec68d8bb6a77`, `90ea0087`, ideal |
| `tms1000.arcmania.outputs` | Electronic Arcade Mania: output array | optional | no | `tms1100_arcmania_output.pla`, 365, `72eedd7fd41de9c9102219f325fe8668a7c02663`, `a1517b15`, ideal |
| `tms1000.mbdtower` | Dark Tower: program | optional | no | `mp7332`, 4096, `7edbff437da371390fa8f28b3d183f833eaa9be9`, `ebeab91a`, ideal |
| `tms1000.mbdtower.outputs` | Dark Tower: output array | optional | no | `tms1400_mbdtower_output.pla`, 557, `72ce6d24cedf9c606f1742cd5620f75907246e87`, `64c84697`, ideal |
| `tms1000.matchnum` | Match Number: program | optional | no | `mp0163`, 1024, `b1d4d8ea563e97ef378b42c44cb3ea4eb6abe0d2`, `37507600`, ideal |
| `tms1000.matchnum.outputs` | Match Number: output array | optional | no | `tms1000_matchnum_output.pla`, 365, `bcec28bf25dc8c81d08851ad8a3f4e89f413017a`, `da29670c`, ideal |
| `tms1000.eleciq` | Electronic I.Q.: program | optional | no | `mp0908`, 1024, `c9a6bcba208969560495ad9f8775f53de16a69c3`, `db59b82c`, ideal |
| `tms1000.eleciq.outputs` | Electronic I.Q.: output array | optional | no | `tms1000_eleciq_output.pla`, 365, `22eed6d9b1fb1e5c9974ea3df16cda71a39aad57`, `b8e04232`, ideal |
| `tms1000.phpball` | Power House Pinball: program | optional | no | `mp1180_tomy_pinb`, 2048, `bc53d1911e88b4e89d951c6f769703105c13389c`, `2163b92d`, ideal |
| `tms1000.phpball.outputs` | Power House Pinball: output array | optional | no | `tms1100_phpball_output.pla`, 365, `ebc7bae1352f39173f1bf0dc10cdc6f635dedab4`, `87e67aaf`, ideal |
| `tms1000.strobe` | Strobe: program | optional | no | `mp3487`, 2048, `69bba74bafc60573ed29451c3939c479851fe867`, `aaa999d3`, ideal |
| `tms1000.strobe.outputs` | Strobe: output array | optional | no | `tms1100_strobe_output.pla`, 365, `1360e9f05bac922a27379058de16c92aca3df663`, `021bc65b`, ideal |
| `tms1000.starwlb` | Star Wars Electronic Laser Battle Game: program | optional | no | `mp3209`, 1024, `5db191462521c4ae0b6955b31d5e8c6de65dd6a0`, `99628f9c`, ideal |
| `tms1000.starwlb.outputs` | Star Wars Electronic Laser Battle Game: output array | optional | no | `tms1000_starwlb_output.pla`, 365, `8c74ca6af5d76425ff451bb5140a8dd2cfde850a`, `80a2d158`, ideal |
| `tms1000.pbmastm` | Electronic Master Mind: program | optional | no | `mp3200`, 1024, `20e3f6aeecce167371bda914f263daf53c50c839`, `059dbb88`, ideal |
| `tms1000.pbmastm.outputs` | Electronic Master Mind: output array | optional | no | `tms1000_pbmastm_output.pla`, 365, `43cc971a4feacfddfe810c8983c65d9eef3ed57b`, `b355c4d9`, ideal |
| `tms1000.astro` | Astro: program | optional | no | `mp1133`, 4096, `05a433cce587d5c0c2d28b5fda5f0853ea6726bf`, `bc21109c`, ideal |
| `tms1000.astro.outputs` | Astro: output array | optional | no | `tms1400_astro_output.pla`, 557, `62ae0d13a1eaafb34f1b27d7df51441b400ccd56`, `eb08957e`, ideal |
| `tms1000.monkeysee` | Monkey See: program | optional | no | `mp0271`, 1024, `226f7688caf4a94a88241d3b61ddc4254e4a918c`, `acab0f05`, ideal |
| `tms1000.monkeysee.outputs` | Monkey See: output array | optional | no | `tms1000_monkeysee_output.pla`, 365, `3ffbabc5d6c9b34cc06d290817d15b2be42d8b17`, `8a010e89`, ideal |
| `tms1000.subwars` | Sub Wars: program | optional | no | `mp3352`, 1024, `65ef77b063c94ff4b6c83dace54ea2f75bd3d6a9`, `5dece1e4`, ideal |
| `tms1000.subwars.outputs` | Sub Wars: output array | optional | no | `tms1000_subwars_output.pla`, 365, `06a875e114b7757c6f4f1727416d1739ebe60931`, `372b9bbc`, ideal |
| `tms1000.ebknight` | Black Knight Pinball: program | optional | no | `mp1296`, 2048, `f60843779f49a8bd28291df3390086e54b9e3f40`, `bc57a46a`, ideal |
| `tms1000.ebknight.outputs` | Black Knight Pinball: output array | optional | no | `tms1100_ebknight_output.pla`, 365, `6eae12503364cfb1f863df0e57970d3e766ec165`, `00db663b`, ideal |
| `tms1000.zodiac` | Zodiac: The Astrology Computer: program | optional | no | `mp3435`, 2048, `a7e82d66314a039fcffeddf99919d9f9ad42d61d`, `ecdc3160`, ideal |
| `tms1000.zodiac.outputs` | Zodiac: The Astrology Computer: output array | optional | no | `tms1100_zodiac_output.bin`, 32, `315e7ca9a18a06ff7dc0b95c6f119e093b15a41f`, `d35d64cb`, ideal |
| `tms1000.esbattle` | Space Battle: program | optional | no | `en-6004_mp0920`, 1024, `be855054b4a98b05b34fd931d5c247c5c0f9b036`, `7460c179`, ideal |
| `tms1000.esbattle.outputs` | Space Battle: output array | optional | no | `tms1000_esbattle_output.pla`, 365, `a5a9dc9bef8adb761845ad548058b55e970517d3`, `861b45a2`, ideal |
| `tms1000.blastit` | Blast It: program | optional | no | `mp0230`, 1024, `76cd8c0e04368aa2150d428018643e1d0b9adda0`, `1eb5f473`, ideal |
| `tms1000.blastit.outputs` | Blast It: output array | optional | no | `tms1000_blastit_output.pla`, 365, `99706d5ad58a76d47446576fac18964e602171c8`, `fa8081df`, ideal |
| `tms1000.qfire` | Quickfire: program | optional | no | `mp3260`, 1024, `6129584c55a1629b458694cdc97edccb77ab00ba`, `f6e28376`, ideal |
| `tms1000.qfire.outputs` | Quickfire: output array | optional | no | `tms1000_qfire_output.pla`, 365, `c8faeff0f88bfea8f032ce5bc583f049e8930c11`, `8f7668a9`, ideal |
| `tms1000.gpoker` | Poker: program | optional | no | `mp2105`, 2048, `d14f00ba9f57e437264d972baa14a14a28ff8719`, `95a8f5b4`, ideal |
| `tms1000.gpoker.outputs` | Poker: output array | optional | no | `tms1100_gpoker_output.pla`, 365, `cc3abd89afb1d2145dc47636553ccd0ba7de70d9`, `f7e2d812`, ideal |
| `tms1000.ditto` | Ditto: program | optional | no | `mp1801`, 512, `4ec334be6835688413637ff9d9d7a5f0d61eba27`, `cee6043b`, ideal |
| `tms1000.ditto.outputs` | Ditto: output array | optional | no | `tms1000_ditto_output.pla`, 365, `e95415e51ffbe5da3bde1484fcd20467dde9f09a`, `2b708a27`, ideal |
| `tms1000.wizatron` | Wiz-A-Tron: program | optional | no | `tmc0907nl_za0379_bsp`, 1024, `b1f27e1f13f4db3b052dd50fb08dbf9c4d8db26e`, `5a6af094`, ideal |
| `tms1000.wizatron.outputs` | Wiz-A-Tron: output array | optional | no | `tms0980_wizatron_output.pla`, 352, `e9fadcef688309adbe6c1c0545aac6883ce4a1ac`, `c0ee5c04`, ideal |
| `tms1000.wizatron.instructions` | Wiz-A-Tron: instruction array | optional | no | `tms0970_common1_instr.pla`, 782, `60a0a3c49ce330bce0c27f15f81d61461d0432ce`, `05306ef8`, ideal |
| `tms1000.wizatron.micro` | Wiz-A-Tron: micro-instruction array | optional | no | `tms0970_common2_micro.pla`, 860, `bff3be9af0e322986f6e545b567c97d70e135c93`, `7f50ab2e`, ideal |
| `tms1000.wizatron.segments` | Wiz-A-Tron: segment array | optional | no | `tms0980_common2_segment.pla`, 157, `08bc4b597686a7aa8b2c9f43b85b62747ffd455b`, `c03cccd8`, ideal |
| `tms1000.lilprof` | Little Professor: program | optional | no | `tmc1993nl`, 1024, `7e1542045d1e731cea81a639c9ac9e91bb233b15`, `e941316b`, ideal |
| `tms1000.lilprof.outputs` | Little Professor: output array | optional | no | `tms0980_lilprof_output.pla`, 352, `57891ffeaf34aafe8a915086c6d2feb78f5113af`, `b7416cc0`, ideal |
| `tms1000.lilprof.instructions` | Little Professor: instruction array | optional | no | `tms0970_common1_instr.pla`, 782, `60a0a3c49ce330bce0c27f15f81d61461d0432ce`, `05306ef8`, ideal |
| `tms1000.lilprof.micro` | Little Professor: micro-instruction array | optional | no | `tms0970_common2_micro.pla`, 860, `bff3be9af0e322986f6e545b567c97d70e135c93`, `7f50ab2e`, ideal |
| `tms1000.lilprof.segments` | Little Professor: segment array | optional | no | `tms0980_common3_segment.pla`, 157, `e0145c729695a4f962970aee0571d42cee6f5a9e`, `b5b3153f`, ideal |
| `tms1000.mathmagi` | Mathemagician: program | optional | no | `mp1030`, 2048, `4756ce42f1ea28ce5fe6498312f8306f10370969`, `a81d7ccb`, ideal |
| `tms1000.comparc` | Computerized Arcade: program | optional | no | `cd7282sl`, 2048, `42ebd3de3449f371b99937f9df39c240d15ac686`, `a10013dd`, ideal |
| `tms1000.xl25` | XL 25: program | optional | no | `mp4486a`, 1024, `377fcc68a517260acd51eb9746cd62914a75d739`, `bd84b515`, ideal |
| `tms1000.xl25.outputs` | XL 25: output array | optional | no | `tms1000c_xl25_output.pla`, 558, `e0fa1b9388948197b4de2edd3cd02fbde1dbabbb`, `06ecc6e0`, ideal |
| `tms1000.quizwizc` | Quiz Wiz Challenger: program | optional | no | `m32001`, 1024, `38c84f7416f79aa679f434a3d35df54cd9aa528a`, `053657eb`, ideal |
| `tms1000.quizwizc.outputs` | Quiz Wiz Challenger: output array | optional | no | `tms1000_quizwizc_output.pla`, 365, `8f61bf736eb41d7029a6b165cc0a184ba0a70a2a`, `475b7053`, ideal |

## Nintendo Game & Watch (`gamewatch`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gamewatch.ball` | Ball: program | **required** | no | `ac-01`, 1856, `8270cb61f9fbff252eafec411b4c67f0171f8687`, `ac94e6e4`, ideal |
| `gamewatch.ball.lcd` | Ball: drawing of the display | **required** | no | `gnw_ball.svg`, 71748, `578882af492b8a9f1eb72e06a547c8b574255fb9`, `7c116eaf`, ideal |
| `gamewatch.flagman` | Flagman: program | optional | no | `fl-02`, 1856, `d03d9a6b278bc11df7839708831241b5fa805f69`, `cc7a99e4`, ideal |
| `gamewatch.flagman.lcd` | Flagman: drawing of the display | optional | no | `gnw_flagman.svg`, 56163, `a363e71d371e5c85835cb3a0679760d0aedc75d5`, `3aa97c65`, ideal |
| `gamewatch.vermin` | Vermin: program | optional | no | `mt-03`, 1856, `d629432ef8e9fbd7bbdc3fbeb45d9bd70d9d571b`, `f8493177`, ideal |
| `gamewatch.vermin.lcd` | Vermin: drawing of the display | optional | no | `gnw_vermin.svg`, 105603, `099120105e80d4753838ea513ffa784c4690cf5f`, `1bd59ef4`, ideal |
| `gamewatch.fires` | Fire (Silver): program | optional | no | `rc-04`, 1856, `fb65826dfd405ad05fe0f5f947c213214bbd61c0`, `154ef27d`, ideal |
| `gamewatch.fires.lcd` | Fire (Silver): drawing of the display | optional | no | `gnw_fires.svg`, 102678, `2873629f0e36d3170bc284fa031a9c6181021495`, `4f61f2f8`, ideal |
| `gamewatch.judge` | Judge: program | optional | no | `ip-15`, 1856, `97bc1b5c383fb4077d982cfdc5a7d7603a0b5e2f`, `f6ed6f62`, ideal |
| `gamewatch.judge.lcd` | Judge: drawing of the display | optional | no | `gnw_judge.svg`, 105108, `cfc1f08465ecc8ac3385bcb078268cbbfca9fc41`, `7760e82e`, ideal |
| `gamewatch.manholeg` | Manhole (Gold): program | optional | no | `mh-06`, 1856, `8da8a714ecbdde7d0f257b52a5014993675a5f3f`, `ae52c425`, ideal |
| `gamewatch.manholeg.lcd` | Manhole (Gold): drawing of the display | optional | no | `gnw_manholeg.svg`, 125607, `18f212ab5738756e0841d6afa401a03f7aaddf7b`, `4b281ff2`, ideal |
| `gamewatch.helmet` | Helmet: program | optional | no | `cn-17`, 1856, `c61f591514de36fb2270038a6505945564c9f90e`, `6d251e2e`, ideal |
| `gamewatch.helmet.lcd` | Helmet: drawing of the display | optional | no | `gnw_helmet.svg`, 109404, `412e69054b95f17fe08545f3c303c11abbe26304`, `0dce1694`, ideal |
| `gamewatch.lion` | Lion: program | optional | no | `ln-08`, 1856, `6f7c960e04b63f1b7d926b598413f4c818b8fe53`, `9677681d`, ideal |
| `gamewatch.lion.lcd` | Lion: drawing of the display | optional | no | `gnw_lion.svg`, 155863, `49d894d6e1d1fb35cd11f08c7ce30518be89dd0f`, `b5a5a4dc`, ideal |
| `gamewatch.pchute` | Parachute: program | optional | no | `pr-21`, 1856, `e71940cd4cee07ba1e62c1c7d9e9b19410e7232d`, `392b545e`, ideal |
| `gamewatch.pchute.lcd` | Parachute: drawing of the display | optional | no | `gnw_pchute.svg`, 169640, `676989a418ae0dfe6bb1b097640422219c930453`, `f30a0b31`, ideal |
| `gamewatch.octopus` | Octopus: program | optional | no | `oc-22`, 1856, `07b4feb9265c83b159f96c7e8ee1c61a2cc17dc5`, `bd27781d`, ideal |
| `gamewatch.octopus.lcd` | Octopus: drawing of the display | optional | no | `gnw_octopus.svg`, 119827, `42c746bef282176d59f57ddf7328f8d034f4ca02`, `efbdaa65`, ideal |
| `gamewatch.popeye` | Popeye (Wide Screen): program | optional | no | `pp-23`, 1856, `ad90659a3ce7169a4df16367c5307435d9f9d956`, `49987769`, ideal |
| `gamewatch.popeye.lcd` | Popeye (Wide Screen): drawing of the display | optional | no | `gnw_popeye.svg`, 218587, `a46ab455f2dd41caabd6c85cfa7dfde70805f157`, `4740bcd5`, ideal |
| `gamewatch.chef` | Chef: program | optional | no | `fp-24`, 1856, `18261a80eec5bf768bb88b803c598f80e078c71f`, `2806ab39`, ideal |
| `gamewatch.chef.lcd` | Chef: drawing of the display | optional | no | `gnw_chef.svg`, 199518, `1c0b7dfff71faa4d4395c19a84454870e403f927`, `ecc18d28`, ideal |
| `gamewatch.mmouse` | Mickey Mouse (Wide Screen): program | optional | no | `mc-25`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `gamewatch.mmouse.lcd` | Mickey Mouse (Wide Screen): drawing of the display | optional | no | `gnw_mmouse.svg`, 181706, `09755abd16222c1a0fe6c7ebb902706440d3e369`, `60cdc76a`, ideal |
| `gamewatch.egg` | Egg: program | optional | no | `mc-25`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `gamewatch.egg.lcd` | Egg: drawing of the display | optional | no | `gnw_egg.svg`, 193119, `bc80114337feefca590e48c823e8488f6b63f896`, `1e469fe5`, ideal |
| `gamewatch.fire` | Fire (Wide Screen): program | optional | no | `fr-27`, 1856, `6b57120a0f9d2fd4dcd65ad57a5f32def71d905f`, `f4c53ef0`, ideal |
| `gamewatch.fire.lcd` | Fire (Wide Screen): drawing of the display | optional | no | `gnw_fire.svg`, 163920, `644d8bed6228fa7e2f541b60fcfc1a0d97df0df6`, `be8a9f05`, ideal |
| `gamewatch.tbridge` | Turtle Bridge: program | optional | no | `tl-28`, 4096, `b50d7f3a527ffe50771ef55fdf8214929bfa2253`, `284e7224`, ideal |
| `gamewatch.tbridge.lcd` | Turtle Bridge: drawing of the display | optional | no | `gnw_tbridge.svg`, 242944, `3f19d1e6584062944e56107d47ebe26335d50f42`, `bf66cb38`, ideal |
| `gamewatch.fireatk` | Fire Attack: program | optional | no | `id-29`, 4096, `63afc3acd8a2a996095fa8ba2dfccd48e5214478`, `5f6e8042`, ideal |
| `gamewatch.fireatk.lcd` | Fire Attack: drawing of the display | optional | no | `gnw_fireatk.svg`, 267914, `1fbc224dac447fe3902920ee3f1afc11150b5962`, `f9eea340`, ideal |
| `gamewatch.stennis` | Snoopy Tennis: program | optional | no | `sp-30`, 4096, `ff601765d88564b1570a59f5b1a4005c7b0fd66c`, `ba1d9504`, ideal |
| `gamewatch.stennis.lcd` | Snoopy Tennis: drawing of the display | optional | no | `gnw_stennis.svg`, 228125, `6f35a4d610c952663761f7ccb74c6650752cac77`, `1134ef9a`, ideal |
| `gamewatch.opanic` | Oil Panic: program | optional | no | `op-51`, 4096, `4bfd0fba94a9927cefc925db8196b063c5dd9b19`, `31c288c9`, ideal |
| `gamewatch.opanic.lcd` | Oil Panic: drawing of the upper display | optional | no | `gnw_opanic_top.svg`, 79771, `15d5ec48cad65759a50ed624e4161a8f2513f704`, `0e1e6485`, ideal |
| `gamewatch.opanic.lcd2` | Oil Panic: drawing of the lower display | optional | no | `gnw_opanic_bottom.svg`, 112962, `97907bea3ca92759a0ea889e80d60d25a701027a`, `ae4f4f1f`, ideal |
| `gamewatch.dkong` | Donkey Kong: program | optional | no | `dk-52`, 4096, `5174570a8d6a601226f51e972bac6735535fe11d`, `5180cbf8`, ideal |
| `gamewatch.dkong.lcd` | Donkey Kong: drawing of the upper display | optional | no | `gnw_dkong_top.svg`, 176843, `fa2e54c04366a30b51de024296b9f94c1cb76d68`, `16c16b84`, ideal |
| `gamewatch.dkong.lcd2` | Donkey Kong: drawing of the lower display | optional | no | `gnw_dkong_bottom.svg`, 145516, `0e263020cbe0e8b88bb68e3176630639b518935e`, `2b711e9d`, ideal |
| `gamewatch.mickdon` | Mickey & Donald: program | optional | no | `dm-53_565`, 4096, `3b65ccf9f98813319410414e11a3231b787cdee6`, `e21fc0f5`, ideal |
| `gamewatch.mickdon.lcd` | Mickey & Donald: drawing of the upper display | optional | no | `gnw_mickdon_top.svg`, 126477, `fe2700711c73940a9488a6d223db4c4e92df4188`, `11e02fce`, ideal |
| `gamewatch.mickdon.lcd2` | Mickey & Donald: drawing of the lower display | optional | no | `gnw_mickdon_bottom.svg`, 122915, `2406c9826f94a345ca9641e51fb26088f434960c`, `b8cf63c2`, ideal |
| `gamewatch.ghouse` | Green House: program | optional | no | `gh-54`, 4096, `708be5fef8dbd9337f5ab35baaca5bdf21e1f36c`, `4df12b4d`, ideal |
| `gamewatch.ghouse.lcd` | Green House: drawing of the upper display | optional | no | `gnw_ghouse_top.svg`, 159258, `e83d114e702b6da3cba4e45bd48edfe9882afac1`, `308c9c86`, ideal |
| `gamewatch.ghouse.lcd2` | Green House: drawing of the lower display | optional | no | `gnw_ghouse_bottom.svg`, 149922, `7a0d6f38ecdbfcd09ab967417fa9d06b5c5c21e4`, `c07c6bb8`, ideal |
| `gamewatch.dkong2` | Donkey Kong II: program | optional | no | `jr-55_560`, 4096, `72f75ccbd84aea094148c872fc7cc1683619a18a`, `46aed0ae`, ideal |
| `gamewatch.dkong2.lcd` | Donkey Kong II: drawing of the upper display | optional | no | `gnw_dkong2_top.svg`, 267462, `20c7af7c64e12273320029eecc5a33ec65d15bc5`, `41bb5414`, ideal |
| `gamewatch.dkong2.lcd2` | Donkey Kong II: drawing of the lower display | optional | no | `gnw_dkong2_bottom.svg`, 390601, `8964f02e8372f5d8dd5e8edfe0b79dae31b59b3a`, `3f85bb01`, ideal |
| `gamewatch.mario` | Mario Bros.: program | optional | no | `mw-56`, 4096, `2f79281bdf2f2afca2fb5bd7b9a3beeffc9c4eb7`, `385e59da`, ideal |
| `gamewatch.mario.lcd` | Mario Bros.: drawing of the left display | optional | no | `gnw_mario_left.svg`, 154916, `ad286039a215dfa0f02bb1caf875d55dedb9b71e`, `8ea82355`, ideal |
| `gamewatch.mario.lcd2` | Mario Bros.: drawing of the right display | optional | no | `gnw_mario_right.svg`, 202902, `87cd54a8104e9bb4f266b137b043e32a0c1d9772`, `cfe8c0ba`, ideal |
| `gamewatch.rshower` | Rain Shower: program | optional | no | `lp-57`, 4096, `d60542e6785ba7b6a44153a66c739787cf670816`, `51a2c5c4`, ideal |
| `gamewatch.rshower.lcd` | Rain Shower: drawing of the left display | optional | no | `gnw_rshower_left.svg`, 135868, `0287fba2c2962aced8156c2ebc4f299c4703acf2`, `806493f1`, ideal |
| `gamewatch.rshower.lcd2` | Rain Shower: drawing of the right display | optional | no | `gnw_rshower_right.svg`, 140445, `a3929e0043ff5132fb4cf7a41edece96926f50d2`, `bead097a`, ideal |
| `gamewatch.lboat` | Life Boat: program | optional | no | `tc-58`, 4096, `22fd62127dda43a0ada2fe89b0518eec8cbe2a25`, `1f88f6a2`, ideal |
| `gamewatch.lboat.lcd` | Life Boat: drawing of the left display | optional | no | `gnw_lboat_left.svg`, 156441, `b1dd24f99496d215a3083a138fc3fff923303d34`, `a1727890`, ideal |
| `gamewatch.lboat.lcd2` | Life Boat: drawing of the right display | optional | no | `gnw_lboat_right.svg`, 155258, `b44d57e2f4a2cecf98e402adf802d16c5934d301`, `76619ad3`, ideal |
| `gamewatch.pinball` | Pinball: program | optional | no | `pb-59.program`, 4096, `69ac9ee63eda67360c21627b7d625093709b5cd9`, `d29dab34`, ideal |
| `gamewatch.pinball.melody` | Pinball: melody | optional | no | `pb-59.melody`, 256, `1bada6caf3609f969421087219e6635f4c135282`, `5c9ccb55`, ideal |
| `gamewatch.pinball.lcd` | Pinball: drawing of the upper display | optional | no | `gnw_pinball_top.svg`, 83191, `b32327b81b788896150e709ab8dc4a2155ae0995`, `abe3edd9`, ideal |
| `gamewatch.pinball.lcd2` | Pinball: drawing of the lower display | optional | no | `gnw_pinball_bottom.svg`, 63618, `73f73d246630d0b9efeb8dc72f37a2b88f735ceb`, `1db44191`, ideal |
| `gamewatch.bjack` | Black Jack: program | optional | no | `bj-60.program`, 4096, `54b0f65ee716d2820a9ed9c743755d2a2d99ce4d`, `8e74f633`, ideal |
| `gamewatch.bjack.melody` | Black Jack: melody | optional | no | `bj-60.melody`, 256, `44d630902e2666c23208f0fd4887262adec9e659`, ideal<br>`bj-60.melody, older dump`, 256, `b65dc590b6eb1de793e980af236ccf8360b3cfee`, `2619224e`, acceptable |
| `gamewatch.bjack.lcd` | Black Jack: drawing of the upper display | optional | no | `gnw_bjack_top.svg`, 75366, `7f2a0256d78eb01e757208ead0fd52ee63ce8efa`, `d36fb4e4`, ideal |
| `gamewatch.bjack.lcd2` | Black Jack: drawing of the lower display | optional | no | `gnw_bjack_bottom.svg`, 112599, `60f3723f81965fe4891f25a3522351872f338389`, `04880ae1`, ideal |
| `gamewatch.squish` | Squish: program | optional | no | `mg-61`, 4096, `969e5425984ba9e5183c68b38b3588f53d1e8e5d`, `79cd509c`, ideal |
| `gamewatch.squish.lcd` | Squish: drawing of the upper display | optional | no | `gnw_squish_top.svg`, 70456, `33854e7ea8f02adceb597c9ba259aa553953e698`, `8d10b94e`, ideal |
| `gamewatch.squish.lcd2` | Squish: drawing of the lower display | optional | no | `gnw_squish_bottom.svg`, 279739, `e625910101896cf3a6d41e28ccda77f902f71c7a`, `7f4bd704`, ideal |
| `gamewatch.bsweep` | Bomb Sweeper: program | optional | no | `bd-62.program`, 4096, `3fbf444ade5bc96cf0073ca72f1d583cb0f48fc5`, `f3ac66ea`, ideal |
| `gamewatch.bsweep.melody` | Bomb Sweeper: melody | optional | no | `bd-62.melody`, 256, `fc488bdf1c2ea5ca84cc66762126bb5874659d8f`, `addc0368`, ideal |
| `gamewatch.bsweep.lcd` | Bomb Sweeper: drawing of the upper display | optional | no | `gnw_bsweep_top.svg`, 218174, `9f7d5973a5f920845c83d30f7ebbbec93232c41e`, `b2c8e895`, ideal |
| `gamewatch.bsweep.lcd2` | Bomb Sweeper: drawing of the lower display | optional | no | `gnw_bsweep_bottom.svg`, 277420, `48390a77b0e436ec7d7e8835923faef787e163d4`, `8a9786cb`, ideal |
| `gamewatch.sbuster` | Safe Buster: program | optional | no | `jb-63.program`, 4096, `c748788da125e77b9d0fe1228f64de71f41af42b`, `231d358d`, ideal |
| `gamewatch.sbuster.melody` | Safe Buster: melody | optional | no | `jb-63.melody`, 256, `52d34265611f786b597653193752d16563dd5e82`, `28cb2914`, ideal |
| `gamewatch.sbuster.lcd` | Safe Buster: drawing of the upper display | optional | no | `gnw_sbuster_top.svg`, 221903, `902998ead1a13d3c26854393283ab622e1fd3f70`, `adb9b67f`, ideal |
| `gamewatch.sbuster.lcd2` | Safe Buster: drawing of the lower display | optional | no | `gnw_sbuster_bottom.svg`, 282593, `fb05b8f4a2cbeeb566ae111cd27ff486c1478d7b`, `12542c5e`, ideal |
| `gamewatch.gcliff` | Gold Cliff: program | optional | no | `mv-64.program`, 4096, `bfb1a1b500321f8ee0b6f07ef8503e64fe6d37c0`, `2448a3bf`, ideal |
| `gamewatch.gcliff.melody` | Gold Cliff: melody | optional | no | `mv-64.melody`, 256, `516dcc8a1edffe02f50d349389caac0676de1eba`, `cb938709`, ideal |
| `gamewatch.gcliff.lcd` | Gold Cliff: drawing of the upper display | optional | no | `gnw_gcliff_top.svg`, 530731, `e7dac1fcbe7b682c9d988443c1446e5ad28d3baa`, `3bb60d8f`, ideal |
| `gamewatch.gcliff.lcd2` | Gold Cliff: drawing of the lower display | optional | no | `gnw_gcliff_bottom.svg`, 519321, `0f87167614c1ba65915fa7205a6bb44778e443a8`, `1117041e`, ideal |
| `gamewatch.zelda` | Zelda: program | optional | no | `zl-65.program`, 4096, `d1f0c64104eb3ecbf370674d5078a3a85b2b7227`, `b96aa64e`, ideal |
| `gamewatch.zelda.melody` | Zelda: melody | optional | no | `zl-65.melody`, 256, `44899ff1c31cf69b105ed83a8bb6576551649379`, ideal<br>`zl-65.melody, older dump`, 256, `7a236775557939050bbcd6f9d0a598d219a032f2`, `3a281b0f`, acceptable |
| `gamewatch.zelda.lcd` | Zelda: drawing of the upper display | optional | no | `gnw_zelda_top.svg`, 283029, `fe01e8a92e6dcf457da87afe6bf39fcf511da9db`, `aaab1d7e`, ideal |
| `gamewatch.zelda.lcd2` | Zelda: drawing of the lower display | optional | no | `gnw_zelda_bottom.svg`, 424886, `33045028bd7e0df4e976e79dc180028c6886359a`, `09f00d09`, ideal |
| `gamewatch.dkjr` | Donkey Kong Jr. (New Wide Screen): program | optional | no | `dj-101`, 4096, `e0ef578e9362eb9a3cab631376df3cf55978f2de`, `8dcfb5d1`, ideal |
| `gamewatch.dkjr.lcd` | Donkey Kong Jr. (New Wide Screen): drawing of the display | optional | no | `gnw_dkjr.svg`, 281202, `fa8321b3d8f81685da763d66fc148d339e6bcd55`, `f8b18d58`, ideal |
| `gamewatch.mariocm` | Mario's Cement Factory (New Wide Screen): program | optional | no | `ml-102_577`, 4096, `8647e36f43a0e37756a3c7b6a3f08d4c8243f1cc`, `c1128dea`, ideal |
| `gamewatch.mariocm.lcd` | Mario's Cement Factory (New Wide Screen): drawing of the display | optional | no | `gnw_mariocm.svg`, 302983, `ce7c5ae7a179ec9bcd17db7d7a27780801f7c1cb`, `32ed7941`, ideal |
| `gamewatch.manhole` | Manhole (New Wide Screen): program | optional | no | `nh-103`, 4096, `b74ae672d8f8a155b2ea4ecee9afbaed95ec0ceb`, `ec03acf7`, ideal |
| `gamewatch.manhole.lcd` | Manhole (New Wide Screen): drawing of the display | optional | no | `gnw_manhole.svg`, 223414, `acb730d8e397eb29988a353e0a9db8ae69913117`, `774d806b`, ideal |
| `gamewatch.tfish` | Tropical Fish: program | optional | no | `tf-104`, 4096, `bc1e1b8f8b282bb886bb076c1c7ce35d00eca6fc`, `53cde918`, ideal |
| `gamewatch.tfish.lcd` | Tropical Fish: drawing of the display | optional | no | `gnw_tfish.svg`, 257396, `0b748c9573ff96b99f4fa0adb17d218e89b56d3f`, `6f457a30`, ideal |
| `gamewatch.smb` | Super Mario Bros. (Crystal Screen): program | optional | no | `ym-801.program`, 4096, `3fa83f88e49ea9d7080fe935ec90ce69acbe8850`, `0dff3b12`, ideal |
| `gamewatch.smb.melody` | Super Mario Bros. (Crystal Screen): melody | optional | no | `ym-801.melody`, 256, `a1ce1e52627767752974ab0d49bec48ead36663e`, `b48c6d90`, ideal |
| `gamewatch.smb.lcd` | Super Mario Bros. (Crystal Screen): drawing of the display | optional | no | `gnw_smb.svg`, 342106, `9b7f41abe4e340e32893ff1ef6e4d696deadc637`, `243224ac`, ideal |
| `gamewatch.smbn` | Super Mario Bros. (New Wide Screen): program | optional | no | `ym-105.program`, 4096, `3fa83f88e49ea9d7080fe935ec90ce69acbe8850`, `0dff3b12`, ideal |
| `gamewatch.smbn.melody` | Super Mario Bros. (New Wide Screen): melody | optional | no | `ym-105.melody`, 256, `a1ce1e52627767752974ab0d49bec48ead36663e`, `b48c6d90`, ideal |
| `gamewatch.smbn.lcd` | Super Mario Bros. (New Wide Screen): drawing of the display | optional | no | `gnw_smbn.svg`, 648313, `06b90993eb9db2a1909509f99ebf00e27c20dcad`, `5808c793`, ideal |
| `gamewatch.climber` | Climber (Crystal Screen): program | optional | no | `dr-802.program`, 4096, `110dc08c65120ab2c76ee647e89aa2726e24ac1a`, `2adcbd6d`, ideal |
| `gamewatch.climber.melody` | Climber (Crystal Screen): melody | optional | no | `dr-802.melody`, 256, `62c05338f42e283030c2d847384037817398890b`, ideal<br>`dr-802.melody, older dump`, 256, `fad00d650b4864135c7d50f6fae735b7fffe720f`, `7c49a3a3`, acceptable |
| `gamewatch.climber.lcd` | Climber (Crystal Screen): drawing of the display | optional | no | `gnw_climber.svg`, 564868, `51047db960c8f110c1b681347cf8efd1d6263b85`, `a50ebd1c`, ideal |
| `gamewatch.climbern` | Climber (New Wide Screen): program | optional | no | `dr-106.program`, 4096, `110dc08c65120ab2c76ee647e89aa2726e24ac1a`, `2adcbd6d`, ideal |
| `gamewatch.climbern.melody` | Climber (New Wide Screen): melody | optional | no | `dr-106.melody`, 256, `62c05338f42e283030c2d847384037817398890b`, ideal<br>`dr-106.melody, older dump`, 256, `fad00d650b4864135c7d50f6fae735b7fffe720f`, `7c49a3a3`, acceptable |
| `gamewatch.climbern.lcd` | Climber (New Wide Screen): drawing of the display | optional | no | `gnw_climbern.svg`, 542453, `7e9c99d372b6e547b9b3e789dca9dee60455a427`, `2ded966e`, ideal |
| `gamewatch.bfight` | Balloon Fight (Crystal Screen): program | optional | no | `bf-803.program`, 4096, `a8974dff85d5f3bacaadb71b86e9b30994b6d129`, `4c8d07ed`, ideal |
| `gamewatch.bfight.melody` | Balloon Fight (Crystal Screen): melody | optional | no | `bf-803.melody`, 256, `e9cb3a340924363eeef5ab453c452b9cc69207b9`, `ffddf9ed`, ideal |
| `gamewatch.bfight.lcd` | Balloon Fight (Crystal Screen): drawing of the display | optional | no | `gnw_bfight.svg`, 586453, `96ed909647229cfde6d733ba10d54ace29e5618a`, `40d81b65`, ideal |
| `gamewatch.bfightn` | Balloon Fight (New Wide Screen): program | optional | no | `bf-107.program`, 4096, `a8974dff85d5f3bacaadb71b86e9b30994b6d129`, `4c8d07ed`, ideal |
| `gamewatch.bfightn.melody` | Balloon Fight (New Wide Screen): melody | optional | no | `bf-107.melody`, 256, `e9cb3a340924363eeef5ab453c452b9cc69207b9`, `ffddf9ed`, ideal |
| `gamewatch.bfightn.lcd` | Balloon Fight (New Wide Screen): drawing of the display | optional | no | `gnw_bfightn.svg`, 558496, `f9a042799a1489f83b07a91827b8b421238a67e8`, `c488000e`, ideal |
| `gamewatch.mariotj` | Mario the Juggler: program | optional | no | `mb-108.program`, 4096, `c3117fd009e4686a149f85fb65786ddffc091eeb`, `f7118bb4`, ideal |
| `gamewatch.mariotj.melody` | Mario the Juggler: melody | optional | no | `mb-108.melody`, 256, `4bbb470ef01777b0c1dbd7b84dc560da6d3b87e7`, `d8cc1f74`, ideal |
| `gamewatch.mariotj.lcd` | Mario the Juggler: drawing of the display | optional | no | `gnw_mariotj.svg`, 210391, `4ecad443142330470384659af1e8dd59bca519e4`, `8f1e6118`, ideal |
| `gamewatch.snoopyp` | Snoopy (Panorama Screen): program | optional | no | `sm-91.program`, 4096, `94e218f464b2ec8c81bd4c0f13f3a3049c4effe9`, `893bd7e3`, ideal |
| `gamewatch.snoopyp.melody` | Snoopy (Panorama Screen): melody | optional | no | `sm-91.melody`, 256, `906eff1d2eaf7ff040d833b4513a995e7026279b`, `09360aaf`, ideal |
| `gamewatch.snoopyp.lcd` | Snoopy (Panorama Screen): drawing of the display | optional | no | `gnw_snoopyp.svg`, 353488, `2abe74299db7241c66f9631b01d0ea336ec411ad`, `30cfa42e`, ideal |
| `gamewatch.popeyep` | Popeye (Panorama Screen): program | optional | no | `pg-92.program`, 4096, `f97969abe63285964ef9585660e82590014bbece`, `f9a2f181`, ideal |
| `gamewatch.popeyep.melody` | Popeye (Panorama Screen): melody | optional | no | `pg-92.melody`, 256, `cb7e4c64639579349aa944e4bfff7b05cf49ce0e`, `ce2a0e03`, ideal |
| `gamewatch.popeyep.lcd` | Popeye (Panorama Screen): drawing of the display | optional | no | `gnw_popeyep.svg`, 541218, `b02c1fec1d8388878b5f21887f19aa5007b8ae43`, `ad93aa24`, ideal |
| `gamewatch.dkjrp` | Donkey Kong Jr. (Panorama Screen): program | optional | no | `cj-93.program`, 4096, `33f6fd1530e5522491851f16d7c9f928b2dbdc3b`, `a2cd5a91`, ideal |
| `gamewatch.dkjrp.melody` | Donkey Kong Jr. (Panorama Screen): melody | optional | no | `cj-93.melody`, 256, `affdb8514d32dc9dbf2ccc1c4a0394e68ebc61cb`, `38946be7`, ideal |
| `gamewatch.dkjrp.lcd` | Donkey Kong Jr. (Panorama Screen): drawing of the display | optional | no | `gnw_dkjrp.svg`, 340751, `5b148557d3ade2e2050ddde879a6cc05e119b446`, `eb3cb98b`, ideal |
| `gamewatch.mbaway` | Mario's Bombs Away: program | optional | no | `tb-94.program`, 4096, `afccfa19dace7c4fcc15a84ecfcfb9d7ae3861e4`, `11d18a48`, ideal |
| `gamewatch.mbaway.melody` | Mario's Bombs Away: melody | optional | no | `tb-94.melody`, 256, `8789d7cd39111fe01848a89748ab91731de5caef`, `60d98353`, ideal |
| `gamewatch.mbaway.lcd` | Mario's Bombs Away: drawing of the display | optional | no | `gnw_mbaway.svg`, 514643, `8e2fd20615d867aac97e443fb977513ff98138b4`, `2ec2f18b`, ideal |
| `gamewatch.mmousep` | Mickey Mouse (Panorama Screen): program | optional | no | `dc-95.program`, 4096, `25c67dac7320fe00990989cd42438461950a68ec`, `39dd864a`, ideal |
| `gamewatch.mmousep.melody` | Mickey Mouse (Panorama Screen): melody | optional | no | `dc-95.melody`, 256, `4e704a1d61126465b14e3889b4a0179c5568b90b`, `6ccde8e3`, ideal |
| `gamewatch.mmousep.lcd` | Mickey Mouse (Panorama Screen): drawing of the display | optional | no | `gnw_mmousep.svg`, 275609, `3ddcb4416bc5b8615b2854434ef78acac204a583`, `bac13689`, ideal |
| `gamewatch.dkcirc` | Donkey Kong Circus: program | optional | no | `mk-96.program`, 4096, `25c67dac7320fe00990989cd42438461950a68ec`, `39dd864a`, ideal |
| `gamewatch.dkcirc.melody` | Donkey Kong Circus: melody | optional | no | `mk-96.melody`, 256, `4e704a1d61126465b14e3889b4a0179c5568b90b`, `6ccde8e3`, ideal |
| `gamewatch.dkcirc.lcd` | Donkey Kong Circus: drawing of the display | optional | no | `gnw_dkcirc.svg`, 367718, `bc000267deab83dfd460aea5c4102a23ac51f169`, `f8571437`, ideal |
| `gamewatch.ssparky` | Spitball Sparky: program | optional | no | `bu-201`, 4096, `1427cca1f3aaf3ef6fc3499171a5220428d9894f`, `ae0d28e7`, ideal |
| `gamewatch.ssparky.lcd` | Spitball Sparky: drawing of the display | optional | no | `gnw_ssparky.svg`, 136929, `b666f675abb8edef65ff402e8bc9a5213b630851`, `66e5d586`, ideal |
| `gamewatch.cgrab` | Crab Grab: program | optional | no | `ud-202`, 4096, `f6d589fac337e2c4acdaa8f1281912feabc54198`, `65e97963`, ideal |
| `gamewatch.cgrab.lcd` | Crab Grab: drawing of the display | optional | no | `gnw_cgrab.svg`, 354770, `8dd44cfb3720740150defdfbebe0bd52a3b3a377`, `d61478aa`, ideal |
| `gamewatch.boxing` | Micro Vs. System: Boxing: program | optional | no | `bx-301_744.program`, 4096, `0b791c9d4874e9534d0a9b7a8968ce02fe4bee96`, `0fdf0303`, ideal |
| `gamewatch.boxing.melody` | Micro Vs. System: Boxing: melody | optional | no | `bx-301_744.melody`, 256, `52880df15ec7513f96482f455ef3d9778aa24750`, `439d943d`, ideal |
| `gamewatch.boxing.lcd` | Micro Vs. System: Boxing: drawing of the display | optional | no | `gnw_boxing.svg`, 265217, `8c80df1295ff0889e16ef9a14e45b27a6ebaa9a2`, `306c733e`, ideal |
| `gamewatch.dkong3` | Micro Vs. System: Donkey Kong 3: program | optional | no | `ak-302.program`, 4096, `94f6ce23677d2150c9f86c4b1954f5f531693b21`, `ed59c15e`, ideal |
| `gamewatch.dkong3.melody` | Micro Vs. System: Donkey Kong 3: melody | optional | no | `ak-302.melody`, 256, `54ebdeff4dd56a8bc2cd39bca1deada14bb90cce`, `8b8f3d55`, ideal |
| `gamewatch.dkong3.lcd` | Micro Vs. System: Donkey Kong 3: drawing of the display | optional | no | `gnw_dkong3.svg`, 292480, `8578bdf4a3814401d9a79867252ee09ed7df253c`, `980d2486`, ideal |
| `gamewatch.dkhockey` | Micro Vs. System: Donkey Kong Hockey: program | optional | no | `hk-303.program`, 4096, `daaca286de326321335fd26d9b435b444787f609`, `dc73eec7`, ideal |
| `gamewatch.dkhockey.melody` | Micro Vs. System: Donkey Kong Hockey: melody | optional | no | `hk-303.melody`, 256, `b0fd9077fb5e59ca2787c828c78c35116c48c245`, `3f61032c`, ideal |
| `gamewatch.dkhockey.lcd` | Micro Vs. System: Donkey Kong Hockey: drawing of the display | optional | no | `gnw_dkhockey.svg`, 263239, `9a7ca67c35fcfb5858227f3ef2a6027c877c64d3`, `3a576c12`, ideal |
| `gamewatch.bassmate` | Bassmate Computer: program | optional | no | `bm-501.program`, 4096, `986b3b84184a987ae383c325700df21d8915f0e2`, `9bdd0501`, ideal |
| `gamewatch.bassmate.melody` | Bassmate Computer: melody | optional | no | `bm-501.melody`, 256, `8be64792fffe5b8913a55b9b2624dd57dc238be7`, `fbe15600`, ideal |
| `gamewatch.bassmate.lcd` | Bassmate Computer: drawing of the upper display | optional | no | `bassmate_top.svg`, 42305, `4d0e5b115adf513f5b3148ca7e39e0acbafd925c`, `0cc056fe`, ideal |
| `gamewatch.bassmate.lcd2` | Bassmate Computer: drawing of the lower display | optional | no | `bassmate_bottom.svg`, 19775, `903ef3944810c0efdc02f46a619891c1ef17c483`, `9561d52d`, ideal |

## LCD handheld games (`lcdgames`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `lcdgames.kdribble` | Double Dribble: program | **required** | no | `584`, 4096, `64567f9f161e830a0634d5c89917ab866c26c0f8`, `1d9022c8`, ideal |
| `lcdgames.kdribble.lcd` | Double Dribble: drawing of the display | **required** | no | `kdribble.svg`, 450349, `b5deb398bb9f5e56e5bbcbe477d54528fb989487`, `0ea4153e`, ideal |
| `lcdgames.kcontra` | Contra: program | optional | no | `773.program`, 4096, `055dd56ec16d63afba61ab866481fd9c029fb54d`, `bf834877`, ideal |
| `lcdgames.kcontra.melody` | Contra: melody | optional | no | `773.melody`, 256, `703938e496db0eeacd14fe7605d4b5c39e0a5bc8`, `23d02b99`, ideal |
| `lcdgames.kcontra.lcd` | Contra: drawing of the display | optional | no | `kcontra.svg`, 721055, `7d8f2fac40605a3fd6f1386c945a53412b2f2b15`, `f1ce8d19`, ideal |
| `lcdgames.ktopgun` | Top Gun: program | optional | no | `598`, 4096, `cda1260c2e1c180995eced04b7d7ff51616dcef5`, `50870b35`, ideal |
| `lcdgames.ktopgun.lcd` | Top Gun: drawing of the display | optional | no | `ktopgun.svg`, 425839, `cbdc7cfaf1785b393c806dabd1a355d325bddc3f`, `f0eb200f`, ideal |
| `lcdgames.kgradius` | Gradius: program | optional | no | `771.program`, 4096, `bb9ebd4e52831cc02cd92dd4b37675f34cf37b8c`, `830c2afc`, ideal |
| `lcdgames.kgradius.melody` | Gradius: melody | optional | no | `771.melody`, 256, `14c5ab2898013a577f678970a648c374749cc66d`, `4c586b73`, ideal |
| `lcdgames.kgradius.lcd` | Gradius: drawing of the display | optional | no | `kgradius.svg`, 638136, `bd75d0c08387a69bbcf4fd100252846499a261b3`, `85dd296e`, ideal |
| `lcdgames.ktmnt` | Teenage Mutant Ninja Turtles: program | optional | no | `774.program`, 4096, `92156c35fbbb414007ee6804fe635128a741d5f1`, `a1064f87`, ideal |
| `lcdgames.ktmnt.melody` | Teenage Mutant Ninja Turtles: melody | optional | no | `774.melody`, 256, `bd91ca1d5cd7e2a62eef05c0033b19dcdbe441ca`, `8270d626`, ideal |
| `lcdgames.ktmnt.lcd` | Teenage Mutant Ninja Turtles: drawing of the display | optional | no | `ktmnt.svg`, 610309, `917c0ed8e83d949e5115c897cacda8d60e42d74d`, `9f48c50d`, ideal |
| `lcdgames.kskatedie` | Skate or Die: program | optional | no | `775.program`, 4096, `1fe0795515c6787c2af1d38f18a5c4c5c9d87408`, `067b11db`, ideal |
| `lcdgames.kskatedie.melody` | Skate or Die: melody | optional | no | `775.melody`, 256, `c33da2415bbd1a414e5dda3b05e139c1d22d267a`, `d8c59670`, ideal |
| `lcdgames.kskatedie.lcd` | Skate or Die: drawing of the display | optional | no | `kskatedie.svg`, 395160, `402dfba32947aac75bc9386079b95e7223f78e6d`, `34fbb7b8`, ideal |
| `lcdgames.kbilly` | The Adventures of Bayou Billy: program | optional | no | `780.program`, 4096, `619dd527187b43276d081cdb1b13e0a9a81f2c6a`, `b8b1f734`, ideal |
| `lcdgames.kbilly.melody` | The Adventures of Bayou Billy: melody | optional | no | `780.melody`, 256, `8fc60081f46e392978d6950c74711fb7ebd154de`, `cd488bea`, ideal |
| `lcdgames.kbilly.lcd` | The Adventures of Bayou Billy: drawing of the display | optional | no | `kbilly.svg`, 598317, `3e5f520733e8b720966028ed6a72062be5381f27`, `fec67ddf`, ideal |
| `lcdgames.kbottom9` | Bottom of the Ninth: program | optional | no | `779.program`, 4096, `01f67fad87648e00278a5aa707a3cd827e6d68cf`, `2f566534`, ideal |
| `lcdgames.kbottom9.melody` | Bottom of the Ninth: melody | optional | no | `779.melody`, 256, `24f1d9b381c3f6a3f9ee1b336593d0ca46744978`, `eaa2aa04`, ideal |
| `lcdgames.kbottom9.lcd` | Bottom of the Ninth: drawing of the display | optional | no | `kbottom9.svg`, 411107, `eba3bee0dba7c2d37405fea6156adc0e2fe6cb07`, `04a50349`, ideal |
| `lcdgames.kloneran` | The Lone Ranger: program | optional | no | `781.program`, 4096, `06c5ef6e7e781b1176d4c1f2445f765ccf18b3f7`, `52b9735f`, ideal |
| `lcdgames.kloneran.melody` | The Lone Ranger: melody | optional | no | `781.melody`, 256, `55089f04833ccb318524ab2b584c4817505f4019`, `a393de36`, ideal |
| `lcdgames.kloneran.lcd` | The Lone Ranger: drawing of the display | optional | no | `kloneran.svg`, 633161, `9e5841dc67e50b789f0161693ebbd75f79915980`, `1fb937ff`, ideal |
| `lcdgames.knascar` | Bill Elliott's NASCAR Racing: program | optional | no | `783.program`, 4096, `199203fad96e0d2b173b876b9746064b0c30dc7b`, `0a08536a`, ideal |
| `lcdgames.knascar.melody` | Bill Elliott's NASCAR Racing: melody | optional | no | `783.melody`, 256, `a3b21eefb170aa54eb53cf56f88b0c00dd29703f`, `ffeef4bc`, ideal |
| `lcdgames.knascar.lcd` | Bill Elliott's NASCAR Racing: drawing of the display | optional | no | `knascar.svg`, 474061, `6fd061eda61f925a9f85cf5fb4b7024f15e1e1fe`, `d30f639a`, ideal |
| `lcdgames.kchqflag` | Chequered Flag: program | optional | no | `783.program`, 4096, `199203fad96e0d2b173b876b9746064b0c30dc7b`, `0a08536a`, ideal |
| `lcdgames.kchqflag.melody` | Chequered Flag: melody | optional | no | `783.melody`, 256, `a3b21eefb170aa54eb53cf56f88b0c00dd29703f`, `ffeef4bc`, ideal |
| `lcdgames.kchqflag.lcd` | Chequered Flag: drawing of the display | optional | no | `kchqflag.svg`, 439251, `eb0fe02a4f285081f0fd422df17bca48498112de`, `8d477ab1`, ideal |
| `lcdgames.kblades` | Blades of Steel: program | optional | no | `782.program`, 4096, `84c64b65d3cabfa20c18f4649c9ede2578b82523`, `3351a35d`, ideal |
| `lcdgames.kblades.melody` | Blades of Steel: melody | optional | no | `782.melody`, 256, `3852c014dc9136566322b4f9e2aab0e3ec3a7387`, `e8bf48ba`, ideal |
| `lcdgames.kblades.lcd` | Blades of Steel: drawing of the display | optional | no | `kblades.svg`, 455154, `ed999ef4b3f0ae94c243219ea8ea1eedd7179c26`, `f17ec8ba`, ideal |
| `lcdgames.knfl` | NFL Football: program | optional | no | `786.program`, 4096, `44cdcd284713ff0b194b24beff9f1b94c8bc63b2`, `0535c565`, ideal |
| `lcdgames.knfl.melody` | NFL Football: melody | optional | no | `786.melody`, 256, `d3c21e2f8491fef101907b8e0871b1e1c1ed58f5`, `6c80263b`, ideal |
| `lcdgames.knfl.lcd` | NFL Football: drawing of the display | optional | no | `knfl.svg`, 571173, `1f3a704f091b78c89c06108ba11310f4072cc178`, `406c5bed`, ideal |
| `lcdgames.ktmnt3` | Teenage Mutant Ninja Turtles 3: Shredder's Last Stand: program | optional | no | `794.program`, 4096, `45badb94fb3e32350efb7e46e2e271c18135e2aa`, `fcbd6f79`, ideal |
| `lcdgames.ktmnt3.melody` | Teenage Mutant Ninja Turtles 3: Shredder's Last Stand: melody | optional | no | `794.melody`, 256, `443c4b9c2564e0901a0777d90ab8c138b24788ea`, `9731c180`, ideal |
| `lcdgames.ktmnt3.lcd` | Teenage Mutant Ninja Turtles 3: Shredder's Last Stand: drawing of the display | optional | no | `ktmnt3.svg`, 563465, `276e42a7dce9d57647b9168a0843dd988d043d88`, `7877c17e`, ideal |
| `lcdgames.ktmntbb` | Teenage Mutant Ninja Turtles: Basketball: program | optional | no | `793.program`, 4096, `1c4161e5c53f6c6dd9752a228f361cf053f181f4`, `0973b329`, ideal |
| `lcdgames.ktmntbb.melody` | Teenage Mutant Ninja Turtles: Basketball: melody | optional | no | `793.melody`, 256, `e9b6d3947c415a3ed520a3dab66a381159dfd79b`, `cddefb96`, ideal |
| `lcdgames.ktmntbb.lcd` | Teenage Mutant Ninja Turtles: Basketball: drawing of the display | optional | no | `ktmntbb.svg`, 873508, `1b300e24a8890ad36a7f6e65ba8d5e41e2de2858`, `cc4bbfbd`, ideal |
| `lcdgames.kbucky` | Bucky O'Hare: program | optional | no | `n58.program`, 4096, `1b55ac64a71af746fd0a0f44266fcc92cca77482`, `7c36a0c4`, ideal |
| `lcdgames.kbucky.melody` | Bucky O'Hare: melody | optional | no | `n58.melody`, 256, `3e9a3843c6ab392f5989f3366df87a2d26cb8620`, `7e99e469`, ideal |
| `lcdgames.kbucky.lcd` | Bucky O'Hare: drawing of the display | optional | no | `kbucky.svg`, 727879, `60c0120c7955a694bb07eb013e42c7a71757ab9f`, `64cde7e6`, ideal |
| `lcdgames.kgarfld` | Garfield: program | optional | no | `n62.program`, 4096, `26d4d891160d254dfd752734e1047126243f88dd`, `5a762049`, ideal |
| `lcdgames.kgarfld.melody` | Garfield: melody | optional | no | `n62.melody`, 256, `76f6a19e8182ee3f00c9f4ef007b5dde75a9c00d`, `232b7d55`, ideal |
| `lcdgames.kgarfld.lcd` | Garfield: drawing of the display | optional | no | `kgarfld.svg`, 581147, `fbf0236cd0d4228403823d2623c6fd2d68349f7a`, `ef2e5a61`, ideal |
| `lcdgames.tgaunt` | Gauntlet: program | optional | no | `583`, 4096, `9f776e8b9b4321e8118481e6b1304f8a38f9932e`, `598d8156`, ideal |
| `lcdgames.tgaunt.lcd` | Gauntlet: drawing of the display | optional | no | `tgaunt.svg`, 713071, `3e57c6aaa665e2874e6e7e051245a81ab7a917b3`, `b2dfb31b`, ideal |
| `lcdgames.tddragon` | Double Dragon: program | optional | no | `593`, 4096, `fee77acf93e057a8b4627389dfd481c6d9cbd02b`, `2642f778`, ideal |
| `lcdgames.tddragon.lcd` | Double Dragon: drawing of the display | optional | no | `tddragon.svg`, 511477, `15fd328e28362402eab1094851dddd8e20a0bcec`, `d3046671`, ideal |
| `lcdgames.tsimquest` | Castlevania II: Simon's Quest: program | optional | no | `581`, 4096, `86255bf9fea63f27d10552fbbfc5f8764846f0ab`, `f6bd105f`, ideal |
| `lcdgames.tsimquest.lcd` | Castlevania II: Simon's Quest: drawing of the display | optional | no | `tsimquest.svg`, 413414, `42cff257f28a1796a66fffd142c95644e0130e3b`, `fe59b341`, ideal |
| `lcdgames.tkarnov` | Karnov: program | optional | no | `582`, 4096, `143e39524f1dea523e0575f327ed189343cc87f5`, `cee85bdd`, ideal |
| `lcdgames.tkarnov.lcd` | Karnov: drawing of the display | optional | no | `tkarnov.svg`, 527432, `087cfde97e106c6fd8c52d3a1138e6bde2ad9289`, `9317066c`, ideal |
| `lcdgames.tvindictr` | Vindicators: program | optional | no | `595`, 4096, `d2cb0f2e21ca2defe49a4b45f4c8e169ae9979ab`, `b574d16f`, ideal |
| `lcdgames.tvindictr.lcd` | Vindicators: drawing of the display | optional | no | `tvindictr.svg`, 314205, `3c8e7ab2cd81de72740b2948def07a2fc000a78a`, `fefe9f31`, ideal |
| `lcdgames.tgaiden` | Ninja Gaiden: program | optional | no | `m82`, 4096, `14396a0010bade0fde705969151200ed432321e7`, `278eafb0`, ideal |
| `lcdgames.tgaiden.lcd` | Ninja Gaiden: drawing of the display | optional | no | `tgaiden.svg`, 588916, `c4b0d4d85e4b58a051920b6b34668847049c57a7`, `5845c630`, ideal |
| `lcdgames.tddragon2` | Double Dragon II: The Revenge: program | optional | no | `m84`, 4096, `44c6ad512a01126799cfbc87634fa04edf81b6af`, `fe4d3618`, ideal |
| `lcdgames.tddragon2.lcd` | Double Dragon II: The Revenge: drawing of the display | optional | no | `tddragon2.svg`, 435894, `578f1b3bf7fe757162d231cd0f93d05bbb120ed1`, `6244f507`, ideal |
| `lcdgames.tbatman` | Batman: program | optional | no | `597`, 4096, `fe811675dc5c5ef9f6f969685c933926c8b9e868`, `8b7acc97`, ideal |
| `lcdgames.tbatman.lcd` | Batman: drawing of the display | optional | no | `tbatman.svg`, 551931, `0508f925f29b2152b41c478447e63c74fce718ad`, `95ae104b`, ideal |
| `lcdgames.tsharr2` | Space Harrier II: program | optional | no | `m91`, 4096, `9889dfec26089313ba2bdac845a75a26742d09e1`, `b207ac79`, ideal |
| `lcdgames.tsharr2.lcd` | Space Harrier II: drawing of the display | optional | no | `tsharr2.svg`, 555177, `2c523531059acdfa3a0cebac9d8f84f1971e1086`, `842f8f7e`, ideal |
| `lcdgames.tstrider` | Strider: program | optional | no | `m92`, 4096, `b037c220c4a456f0dac67d759736f202a7609ee5`, `4b488e8f`, ideal |
| `lcdgames.tstrider.lcd` | Strider: drawing of the display | optional | no | `tstrider.svg`, 554858, `9d67a96affee18dacaf3d49d89f60940c33492aa`, `12767799`, ideal |
| `lcdgames.tgoldnaxe` | Golden Axe: program | optional | no | `m94`, 4096, `23716e2a7c4bb4842b2af1a43fe88db44e18dc17`, `af183fbf`, ideal |
| `lcdgames.tgoldnaxe.lcd` | Golden Axe: drawing of the display | optional | no | `tgoldnaxe.svg`, 605525, `bf9c2a1f4ae98ebe5eb9d381b0729588a150fa27`, `9c1097c5`, ideal |
| `lcdgames.trobocop2` | Robocop 2: program | optional | no | `m96`, 4096, `04275833e1a79fd33226faf060890b66ae54e1d3`, `3704b60c`, ideal |
| `lcdgames.trobocop2.lcd` | Robocop 2: drawing of the display | optional | no | `trobocop2.svg`, 463572, `2932825ca03e008e5c2993882d363ae00df43f26`, `0218c1d9`, ideal |
| `lcdgames.taltbeast` | Altered Beast: program | optional | no | `m88`, 4096, `78371230dff872d6c07eefdbc4856c2a3336eb61`, `1b3d15e7`, ideal |
| `lcdgames.taltbeast.lcd` | Altered Beast: drawing of the display | optional | no | `taltbeast.svg`, 667931, `ad005deaa35189e59317a07d860403adeef51aad`, `a642d5f7`, ideal |
| `lcdgames.tmegaman3` | Mega Man 3: program | optional | no | `ma4`, 4096, `0b67db3fe6ffcdee0427d9fea895de6943a28abc`, `851ef37a`, ideal |
| `lcdgames.tmegaman3.lcd` | Mega Man 3: drawing of the display | optional | no | `tmegaman3.svg`, 320824, `0fc68b999aa4d00eef3fa1d1226dfdf8ee2aeb7b`, `770e9497`, ideal |
| `lcdgames.tsf2010` | Street Fighter 2010: The Final Fight: program | optional | no | `ma2`, 4096, `c5f90b860128658576bb837e9cabbb3045ad2756`, `764b3757`, ideal |
| `lcdgames.tsf2010.lcd` | Street Fighter 2010: The Final Fight: drawing of the display | optional | no | `tsf2010.svg`, 595191, `4389580e3d47dda0243b01625427013eb7ec4336`, `78f96bad`, ideal |
| `lcdgames.tswampt` | Swamp Thing: program | optional | no | `mb0`, 4096, `60716d3bba92dc8ac3f1ee29c5734c9e894a1aff`, `8433530c`, ideal |
| `lcdgames.tswampt.lcd` | Swamp Thing: drawing of the display | optional | no | `tswampt.svg`, 578544, `176426fe9bf4855256e0ff7804ca48e619fa0cf3`, `921e2b43`, ideal |
| `lcdgames.tspidman` | Spider-Man: program | optional | no | `ma5`, 4096, `7c10434ae899637264de706045d48e3fce1d30a7`, `2624daed`, ideal |
| `lcdgames.tspidman.lcd` | Spider-Man: drawing of the display | optional | no | `tspidman.svg`, 605375, `69043096e28709821ddc26ef05f60f353fc3e35d`, `6c032ce4`, ideal |
| `lcdgames.txmen` | X-Men: program | optional | no | `ma7`, 4096, `aa24fbc3a4117ea51ebf951ee343a36c77692b72`, `6f3ff34f`, ideal |
| `lcdgames.txmen.lcd` | X-Men: drawing of the display | optional | no | `txmen.svg`, 543273, `bd57cba8f380185beda2eb5ea7b5d1f25c8d447b`, `039b37bb`, ideal |
| `lcdgames.tddragon3` | Double Dragon 3: The Rosetta Stone: program | optional | no | `ma6`, 4096, `54dd05124b4c605975b0cb1eadd7456ff4a94d68`, `8e2da0d9`, ideal |
| `lcdgames.tddragon3.lcd` | Double Dragon 3: The Rosetta Stone: drawing of the display | optional | no | `tddragon3.svg`, 615734, `e2717db6c0279da4813550f0035a23bdaaa8b7bb`, `4c94d574`, ideal |
| `lcdgames.tflash` | The Flash: program | optional | no | `mb5`, 4096, `49a7a931450cf27fe69076c4e15ffb34814e25d4`, `f7f1d082`, ideal |
| `lcdgames.tflash.lcd` | The Flash: drawing of the display | optional | no | `tflash.svg`, 587863, `fa8b4610a914de8ae95123c4273a12cdb4353a39`, `8ddb9391`, ideal |
| `lcdgames.trobhood` | Robin Hood: program | optional | no | `583`, 4096, `9f776e8b9b4321e8118481e6b1304f8a38f9932e`, `598d8156`, ideal |
| `lcdgames.trobhood.lcd` | Robin Hood: drawing of the display | optional | no | `trobhood.svg`, 704816, `8f68a7f4240489d42934d3875f82456aceabfb48`, `f4b94f32`, ideal |
| `lcdgames.tpitfight` | Pit-Fighter: program | optional | no | `ma8`, 4096, `f857da9a498dfbae10307c55f3c4e49c94fe4ea8`, `8470a539`, ideal |
| `lcdgames.tpitfight.lcd` | Pit-Fighter: drawing of the display | optional | no | `tpitfight.svg`, 330535, `e489c63a4bbbf9f146a25a451227f1916df7e868`, `5407b415`, ideal |
| `lcdgames.trockteer` | The Rocketeer: program | optional | no | `m96`, 4096, `04275833e1a79fd33226faf060890b66ae54e1d3`, `3704b60c`, ideal |
| `lcdgames.trockteer.lcd` | The Rocketeer: drawing of the display | optional | no | `trockteer.svg`, 558128, `5cd94655654614206ed11844ba31650edb51eb22`, `70ff1f46`, ideal |
| `lcdgames.tmchammer` | MC Hammer: U Can't Touch This: program | optional | no | `n63.program`, 4096, `296689be1ee05238e52e9882812868b2ea96202c`, `303aa6f7`, ideal |
| `lcdgames.tmchammer.melody` | MC Hammer: U Can't Touch This: melody | optional | no | `n63.melody`, 256, `c00ae3b7c64dd9db96eab520fe674a40571fc15f`, `77c1a5a3`, ideal |
| `lcdgames.tmchammer.lcd` | MC Hammer: U Can't Touch This: drawing of the display | optional | no | `tmchammer.svg`, 456487, `092396c56adae7f872c3b5916ef3ecf67ab30161`, `1cd10ff3`, ideal |
| `lcdgames.tbtoads` | Battletoads: program | optional | no | `mb3`, 4096, `2be97e63dfed51313e180d7388dd431058db5a51`, `8fa4c55a`, ideal |
| `lcdgames.tbtoads.lcd` | Battletoads: drawing of the display | optional | no | `tbtoads.svg`, 694417, `def54ab2f10123246f7809fc3caf3e9d26800f87`, `c0fbc25d`, ideal |
| `lcdgames.thook` | Hook: program | optional | no | `mb7`, 4096, `f4a09ab95c968b0ddbe56cd7bb2667881c145731`, `7eb1a6e2`, ideal |
| `lcdgames.thook.lcd` | Hook: drawing of the display | optional | no | `thook.svg`, 680544, `438b0fe6f4c0196952bd179075498d6bd19c3e48`, `bddefb9b`, ideal |
| `lcdgames.tbttf` | Back to the Future: program | optional | no | `mc3`, 4096, `c09fa5caac8b574f8460265b98c0bea1d5e78c6a`, `9c37a23c`, ideal |
| `lcdgames.tbttf.lcd` | Back to the Future: drawing of the display | optional | no | `tbttf.svg`, 667741, `9b622e08cc44e3d48b71a283cd07b89fbcc6faa4`, `1a57e35a`, ideal |
| `lcdgames.taddams` | The Addams Family: program | optional | no | `mc2`, 4096, `676ada238c389d1dd02dcb29731d69624f60b342`, `af33d432`, ideal |
| `lcdgames.taddams.lcd` | The Addams Family: drawing of the display | optional | no | `taddams.svg`, 554703, `088dbfbe760b782988bbfe6d29d89b8427844992`, `85f15123`, ideal |
| `lcdgames.thalone` | Home Alone: program | optional | no | `mc7`, 4096, `20c9ffcf914db61aba03716fe146bac42873ac82`, `eceda335`, ideal |
| `lcdgames.thalone.lcd` | Home Alone: drawing of the display | optional | no | `thalone.svg`, 494279, `061413d6e0893106b335ca42cf0260f45c7dacc7`, `2479d88d`, ideal |
| `lcdgames.tgaiden3` | Ninja Gaiden III: program | optional | no | `md6`, 4096, `ca1e9f87706e44fb14c302626bdb4d1b274ffe03`, `00037018`, ideal |
| `lcdgames.tgaiden3.lcd` | Ninja Gaiden III: drawing of the display | optional | no | `tgaiden3.svg`, 512535, `c50279d8133f5fb4d1e3da5c6ebefbc9bbd9dbcd`, `c9006c7b`, ideal |
| `lcdgames.txmenpx` | X-Men: Project X: program | optional | no | `md3`, 4096, `f94b1e3e60f002398b39c98946469dd1a6aa8e77`, `11c2b09a`, ideal |
| `lcdgames.txmenpx.lcd` | X-Men: Project X: drawing of the display | optional | no | `txmenpx.svg`, 572583, `78ac7cd32b36f214b5e6eada725378ccbca91987`, `b98f3134`, ideal |
| `lcdgames.thalone2` | Home Alone 2: Lost in New York: program | optional | no | `md7`, 4096, `9024f74e34056f90b7dbf439300797183f74eb00`, `ac8a21e9`, ideal |
| `lcdgames.thalone2.lcd` | Home Alone 2: Lost in New York: drawing of the display | optional | no | `thalone2.svg`, 748928, `7df9654b7f700662f29ca7cabe25ac78b2c4b04b`, `d42ec743`, ideal |
| `lcdgames.tsonic` | Sonic The Hedgehog: program | optional | no | `n71.program`, 4096, `bf8d0ab88d153fabc688ffec19959209ca79c3db`, `44cafd68`, ideal |
| `lcdgames.tsonic.melody` | Sonic The Hedgehog: melody | optional | no | `n71.melody`, 256, `81cb75d73fab4479cd92fcb13d9cb03cec2afdd5`, `bae258c8`, ideal |
| `lcdgames.tsonic.lcd` | Sonic The Hedgehog: drawing of the display | optional | no | `tsonic.svg`, 541491, `fa944958eb64e8283d35951ff105cead28e6ab8a`, `ac6bff26`, ideal |
| `lcdgames.trobocop3` | Robocop 3: program | optional | no | `mc6`, 4096, `3165c85e16c062d2d9d0c0f1b1f6bd6079b4de15`, `07b44e4c`, ideal |
| `lcdgames.trobocop3.lcd` | Robocop 3: drawing of the display | optional | no | `trobocop3.svg`, 612142, `e8f692deecf489be22be570510175b750d65d5c5`, `b55c1440`, ideal |
| `lcdgames.tdummies` | The Incredible Crash Dummies: program | optional | no | `me0`, 4096, `0b26913a3fd2fde2b39549f0f7cbc3daaa41eb50`, `29efae4a`, ideal |
| `lcdgames.tdummies.lcd` | The Incredible Crash Dummies: drawing of the display | optional | no | `tdummies.svg`, 525535, `937b3edd9c0949b9f7d01ef8920ac63b61e64909`, `b0db8655`, ideal |
| `lcdgames.tsfight2` | Street Fighter II: program | optional | no | `me1`, 4096, `350417d101ce034b3974b4a1d2e04bcb3bf70605`, `73384e94`, ideal |
| `lcdgames.tsfight2.lcd` | Street Fighter II: drawing of the display | optional | no | `tsfight2.svg`, 630444, `8e18d0cfd629478973f2c857105daad70eae46d9`, `42b82c9b`, ideal |
| `lcdgames.twworld` | Wayne's World: program | optional | no | `me7`, 4096, `539989e12bbc4a719818546c5edcfda02b98210e`, `dcb16d98`, ideal |
| `lcdgames.twworld.lcd` | Wayne's World: drawing of the display | optional | no | `twworld.svg`, 527901, `e9c5adfb02b860fb97968957f282e685b1a4e3bc`, `515fede8`, ideal |
| `lcdgames.tjpark` | Jurassic Park: program | optional | no | `mf4`, 4096, `4cfa743dcd6e44a3c1f56206d5824fddba16df01`, `f66faf73`, ideal |
| `lcdgames.tjpark.lcd` | Jurassic Park: drawing of the display | optional | no | `tjpark.svg`, 812619, `97f67bb496d985b62dc094f6f1d6b5597a4df895`, `04d85ec6`, ideal |
| `lcdgames.tsonic2` | Sonic The Hedgehog 2: program | optional | no | `n86.program`, 4096, `b7eb1f56cbc781ba0b90f6b4b5b51944120733cc`, `782874c5`, ideal |
| `lcdgames.tsonic2.melody` | Sonic The Hedgehog 2: melody | optional | no | `n86.melody`, 256, `222772d311fd3b3b05d80cfd539c2c862bed0be5`, `c16fa2b2`, ideal |
| `lcdgames.tsonic2.lcd` | Sonic The Hedgehog 2: drawing of the display | optional | no | `tsonic2.svg`, 667927, `24ffbc8fae606dcd2f60a4d95fe1dcfd261c3576`, `d2c52e67`, ideal |
| `lcdgames.tsddragon` | Super Double Dragon: program | optional | no | `mf5`, 4096, `470eb2f09a58ef05eb0b7c8e11380ad1d8ce4e1a`, `264c8e82`, ideal |
| `lcdgames.tsddragon.lcd` | Super Double Dragon: drawing of the display | optional | no | `tsddragon.svg`, 753572, `4e4acb1b97845e529522ba21de846ce1dc74357d`, `0759388b`, ideal |
| `lcdgames.tdennis` | Dennis the Menace: program | optional | no | `mf9`, 4096, `1b3a170f32deec98e54ad09c04b404f5ae03dcea`, `d95f54d5`, ideal |
| `lcdgames.tdennis.lcd` | Dennis the Menace: drawing of the display | optional | no | `tdennis.svg`, 754896, `b84ef988051a6a883f3435a779ea67e544d50dae`, `6e7512c3`, ideal |
| `lcdgames.ttransf2` | Transformers: Generation 2: program | optional | no | `mg2`, 4096, `b1bc3887c5088b3fe359585658e5c5236c09af9e`, `65c0f456`, ideal |
| `lcdgames.ttransf2.lcd` | Transformers: Generation 2: drawing of the display | optional | no | `ttransf2.svg`, 727708, `9ce35bbfe1ea61c431eccaf32274faa4181587da`, `bd527f23`, ideal |
| `lcdgames.topaliens` | Operation: Aliens: program | optional | no | `mj1`, 4096, `f18f7cf842cddecf90d05ab0f90257bb76514f54`, `ccc196cf`, ideal |
| `lcdgames.topaliens.lcd` | Operation: Aliens: drawing of the display | optional | no | `topaliens.svg`, 1214917, `efac0833f421212a81a8fc9b35c97369375aa1a9`, `cbd57ab4`, ideal |
| `lcdgames.tmkombat` | Mortal Kombat: program | optional | no | `mg6`, 4096, `a711199c2623979f19c11067ebfff9355256c2c3`, `f6375dc7`, ideal |
| `lcdgames.tmkombat.lcd` | Mortal Kombat: drawing of the display | optional | no | `tmkombat.svg`, 841871, `4d093f34c64caf60233e156fe160d8fceb15b6c6`, `3bd5a963`, ideal |
| `lcdgames.tshadow` | The Shadow: program | optional | no | `mj5`, 4096, `30cae8b783a4f388193aee248fa18c6c1042e0ec`, `09822d73`, ideal |
| `lcdgames.tshadow.lcd` | The Shadow: drawing of the display | optional | no | `tshadow.svg`, 946494, `94fcef33066e97266efcd0d91b60229859088b36`, `e62de82e`, ideal |
| `lcdgames.tskelwarr` | Skeleton Warriors: The Dark Crusade: program | optional | no | `mk0`, 4096, `74ff143605684df0c70db604a5f22dbf512044d7`, `dc7827a1`, ideal |
| `lcdgames.tskelwarr.lcd` | Skeleton Warriors: The Dark Crusade: drawing of the display | optional | no | `tskelwarr.svg`, 1125043, `70e06a7fe8a1a8b8fee483c08522996da9917501`, `ee086073`, ideal |
| `lcdgames.tbatfor` | Batman Forever: Double Dose of Doom: program | optional | no | `mk3`, 4096, `0c89e21024315ce7c086af5390c60f5766028c4f`, `9993c382`, ideal |
| `lcdgames.tbatfor.lcd` | Batman Forever: Double Dose of Doom: drawing of the display | optional | no | `tbatfor.svg`, 902412, `fa8b4198099748570a9cc9772c81aa583ac7ea72`, `d92d799e`, ideal |
| `lcdgames.tjdredd` | Judge Dredd: program | optional | no | `mk5`, 4096, `9a190197c5751b43a9ab2dc8c536934dc5fc5e83`, `7beee5a7`, ideal |
| `lcdgames.tjdredd.lcd` | Judge Dredd: drawing of the display | optional | no | `tjdredd.svg`, 1051637, `9838e2ae5806a48be595f53e6096b7c150b91651`, `0f3541c6`, ideal |
| `lcdgames.tapollo13` | Apollo 13: program | optional | no | `10_07`, 4096, `d5de99d5e0ee08ec2ebeef7189ebac1c008d2e7d`, `63d0deaa`, ideal |
| `lcdgames.tapollo13.lcd` | Apollo 13: drawing of the display | optional | no | `tapollo13.svg`, 643219, `d67367212f2be1685de0f3acaebaae0dc67734c4`, `f4b94141`, ideal |
| `lcdgames.tgoldeye` | 007: GoldenEye: program | optional | no | `10_06`, 4096, `3c90c0fa43e6e5e1f76b306e402f902d19175c96`, `fe053efb`, ideal |
| `lcdgames.tgoldeye.lcd` | 007: GoldenEye: drawing of the display | optional | no | `tgoldeye.svg`, 938956, `23555bd5fdaebed190ce02054a8ee681c88a8afb`, `c4ad9836`, ideal |
| `lcdgames.tkazaam` | Kazaam: program | optional | no | `10_18`, 4096, `fdaea736e1df46c19fca08ed981e9659e038d15a`, `aa796372`, ideal |
| `lcdgames.tkazaam.lcd` | Kazaam: drawing of the display | optional | no | `tkazaam.svg`, 929109, `bcf64df4f342d16d5fd3d4cb503fceb1e5485591`, `5eb178d4`, ideal |
| `lcdgames.tsjam` | Space Jam: program | optional | no | `10_23`, 4096, `f0ecbd6f65fe72ce2d8a452685be2e77a63fc9f0`, `6eaabfbd`, ideal |
| `lcdgames.tsjam.lcd` | Space Jam: drawing of the display | optional | no | `tsjam.svg`, 1046158, `f277a064e6ecd6219c930736a0bdf56196279b42`, `29187365`, ideal |
| `lcdgames.tinday` | Independence Day: program | optional | no | `10_16`, 4096, `06326b26d0f6757180724ba0bdeb4110cc7e29d6`, `77c2c2f7`, ideal |
| `lcdgames.tinday.lcd` | Independence Day: drawing of the display | optional | no | `tinday.svg`, 1162716, `0348f0aca5d9b8e24f83c7e73b5e31f419fe60df`, `97056e62`, ideal |
| `lcdgames.tbatmana` | Batman: The Animated Series: program | optional | no | `n81.program`, 4096, `d55c2fb92fb9bd41d6001f42143691b84f3f389a`, `efb3f122`, ideal |
| `lcdgames.tbatmana.melody` | Batman: The Animated Series: melody | optional | no | `n81.melody`, 256, `5c286ae1bfc943bbe8c8f4cdc9c8b73d9b3c186e`, `56ba8fe5`, ideal |
| `lcdgames.tbatmana.lcd` | Batman: The Animated Series: drawing of the display | optional | no | `tbatmana.svg`, 618872, `d8c52441466943254bffcd6449af47a9fad6296b`, `8c721273`, ideal |
| `lcdgames.tmigmax` | Mighty Max: program | optional | no | `nd1.program`, 4096, `829c722bf2c9554cb22baa6e987034c417196cc4`, `0950a05e`, ideal |
| `lcdgames.tmigmax.melody` | Mighty Max: melody | optional | no | `nd1.melody`, 256, `6bf2e3e8cecf9ec659ca587d53a2428521b702d8`, `9f8e719a`, ideal |
| `lcdgames.tmigmax.lcd` | Mighty Max: drawing of the display | optional | no | `tmigmax.svg`, 735451, `ade145888aee60aac1a184d5b35754711dab22a0`, `4d83d754`, ideal |
| `lcdgames.tgargnf` | Gargoyles: Night Flight: program | optional | no | `ne1.program`, 4096, `dc01a89ac856133f948453aca5367b49d1b4b42b`, `187b1f47`, ideal |
| `lcdgames.tgargnf.melody` | Gargoyles: Night Flight: melody | optional | no | `ne1.melody`, 256, `81590f6a6c2b1aa53a9e9260a0e79eb4ce2f2d62`, `840cfed6`, ideal |
| `lcdgames.tgargnf.lcd` | Gargoyles: Night Flight: drawing of the display | optional | no | `tgargnf.svg`, 1110760, `2c382b483683f1b9ea9ba2dd7d27479c0524a511`, `7883d3a7`, ideal |
| `lcdgames.tsuperman` | Superman: program | optional | no | `ne1.program`, 4096, `dc01a89ac856133f948453aca5367b49d1b4b42b`, `187b1f47`, ideal |
| `lcdgames.tsuperman.melody` | Superman: melody | optional | no | `ne1.melody`, 256, `81590f6a6c2b1aa53a9e9260a0e79eb4ce2f2d62`, `840cfed6`, ideal |
| `lcdgames.tsuperman.lcd` | Superman: drawing of the display | optional | no | `tsuperman.svg`, 853009, `d25a0198a705ed84ef00a9020819d047f10192a6`, `d9a4a681`, ideal |
| `lcdgames.taynyoke` | Tayny okeana: program | optional | no | `im-03.bin`, 1856, `07b4feb9265c83b159f96c7e8ee1c61a2cc17dc5`, `bd27781d`, ideal |
| `lcdgames.taynyoke.lcd` | Tayny okeana: drawing of the display | optional | no | `taynyoke.svg`, 93910, `1fe427a60bbf78fdf29ea401ec86b225098b68bb`, `da7a835e`, ideal |
| `lcdgames.vespovar` | Vesyolyy povar: program | optional | no | `im-04.bin`, 1856, `18261a80eec5bf768bb88b803c598f80e078c71f`, `2806ab39`, ideal |
| `lcdgames.vespovar.lcd` | Vesyolyy povar: drawing of the display | optional | no | `vespovar.svg`, 144128, `e15bf643f17b7ead37407c985e053e6434683d7c`, `dcd1c073`, ideal |
| `lcdgames.nupogodi` | Nu, pogodi!: program | optional | no | `im-02.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.nupogodi.lcd` | Nu, pogodi!: drawing of the display | optional | no | `nupogodi.svg`, 154233, `249ca7ec78066b57f9a18e48ada64712c944e461`, `42cfb84a`, ideal |
| `lcdgames.ehockey` | Hockey: program | optional | no | `im-10.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.ehockey.lcd` | Hockey: drawing of the display | optional | no | `ehockey.svg`, 94977, `4353505709612344cd3b597c3b4e9f6b441ddb66`, `98cf43b0`, ideal |
| `lcdgames.rkosmosa` | Razvedchiki kosmosa: program | optional | no | `im-13.bin`, 1856, `2b74f8437b881fbb62b61f25435a5bfc66872a9a`, `553e2b09`, ideal |
| `lcdgames.rkosmosa.lcd` | Razvedchiki kosmosa: drawing of the display | optional | no | `rkosmosa.svg`, 81420, `0906d933f4cda39ee1e57b502651a821e61e95ef`, `dc6632be`, ideal |
| `lcdgames.okhota` | Okhota: program | optional | no | `im-16.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.okhota.lcd` | Okhota: drawing of the display | optional | no | `okhota.svg`, 117838, `c876ea16bd8af033086e2e20860d2e1d09296d59`, `7de707c6`, ideal |
| `lcdgames.biathlon` | Biathlon: program | optional | no | `im-19.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.biathlon.lcd` | Biathlon: drawing of the display | optional | no | `biathlon.svg`, 116377, `671f9496e2bfe7b4800ee7bad039485e19958428`, `fadf729e`, ideal |
| `lcdgames.vfutbol` | Vesyolye futbolisty: program | optional | no | `im-22.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.vfutbol.lcd` | Vesyolye futbolisty: drawing of the display | optional | no | `vfutbol.svg`, 131901, `288aa41bade08c61e0d346b9c1109179564e34ed`, `85811308`, ideal |
| `lcdgames.krybolov` | Kot-rybolov: program | optional | no | `im-32.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.krybolov.lcd` | Kot-rybolov: drawing of the display | optional | no | `krybolov.svg`, 132804, `18f1300afa601deb6ac01dcf7dca88187b7940a3`, `4e3e70d3`, ideal |
| `lcdgames.kvakazad` | Kvaka-zadavaka: program | optional | no | `im-33.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.kvakazad.lcd` | Kvaka-zadavaka: drawing of the display | optional | no | `kvakazad.svg`, 131961, `25d9e273f056c10e3a5bc4476ce980bfdb8095e1`, `37b27420`, ideal |
| `lcdgames.atakaast` | Ataka asteroidov: program | optional | no | `im-53.bin`, 1856, `7e94fc255f32db725d5aa9e196088e490c1a1443`, `cb820c32`, ideal |
| `lcdgames.atakaast.lcd` | Ataka asteroidov: drawing of the display | optional | no | `atakaast.svg`, 105570, `bc25969f4d6fa75b320130c920ac0bdc8fb44cbd`, `3d79aacc`, ideal |
| `lcdgames.kosmicmt` | Kosmicheskiy most: program | optional | no | `im-09.bin`, 1856, `6b57120a0f9d2fd4dcd65ad57a5f32def71d905f`, `f4c53ef0`, ideal |
| `lcdgames.kosmicmt.lcd` | Kosmicheskiy most: drawing of the display | optional | no | `kosmicmt.svg`, 124578, `6e72f7f517da754075af11283d71fc8d24ac0529`, `913324ef`, ideal |
| `lcdgames.vinnpukh` | Vinni-Pukh: program | optional | no | `vinnpukh.program`, 4096, `33f6fd1530e5522491851f16d7c9f928b2dbdc3b`, `a2cd5a91`, ideal |
| `lcdgames.vinnpukh.melody` | Vinni-Pukh: melody | optional | no | `vinnpukh.melody`, 256, `affdb8514d32dc9dbf2ccc1c4a0394e68ebc61cb`, `38946be7`, ideal |
| `lcdgames.vinnpukh.lcd` | Vinni-Pukh: drawing of the display | optional | no | `vinnpukh.svg`, 193376, `313f164706c3d24e2fc1363ff9730a21e5b1ca6c`, `69c4e5c5`, ideal |
| `lcdgames.auslalom` | Autoslalom: program | optional | no | `im-23.bin`, 1856, `eabd04722811d1cc6519db9386b14a535f5aa865`, `3b6e726f`, ideal |
| `lcdgames.auslalom.lcd` | Autoslalom: drawing of the display | optional | no | `auslalom.svg`, 117520, `f0de58b1fe2f7c18fc219f9f9a94c227ca1245e4`, `2f90fd4c`, ideal |
| `lcdgames.supkubik` | Superkubiki: program | optional | no | `im-20`, 4096, `3815b52ff69891d9a4915e4ad396114404cb608c`, ideal |
| `lcdgames.supkubik.lcd` | Superkubiki: drawing of the display | optional | no | `supkubik.svg`, 115698, `2ac980f6b0c01bbada162c4f826684a932532c61`, ideal |
| `lcdgames.vesarif` | Vesolaya arifmetika: program | optional | no | `vesarif.program`, 4096, `40dcda3616c9f430e04e20aef22e7db6b2b94f37`, `ae9053ef`, ideal |
| `lcdgames.vesarif.melody` | Vesolaya arifmetika: melody | optional | no | `vesarif.melody`, 256, `18db11d27d8af2fddf8bba8080e05e2fa50b8215`, `28fb8872`, ideal |
| `lcdgames.vesarif.lcd` | Vesolaya arifmetika: drawing of the display | optional | no | `vesarif.svg`, 81240, `63d53e5718b1a014a5cfd7dffa5cb17469fa3182`, `27121109`, ideal |
| `lcdgames.uchitari` | Uchitel' arifmetiki: program | optional | no | `uchitari.program`, 4096, `10d90f63813cddc5c986ed3942c64ee6d67f545e`, `1d2d7abb`, ideal |
| `lcdgames.uchitari.melody` | Uchitel' arifmetiki: melody | optional | no | `uchitari.melody`, 256, `a36e246b215499b7392c28fddf1aad499016a480`, `28041942`, ideal |
| `lcdgames.uchitari.lcd` | Uchitel' arifmetiki: drawing of the display | optional | no | `uchitari.svg`, 98294, `a05713d571824d11f037b7592c0d280e418dc8b3`, `f84b9d59`, ideal |
| `lcdgames.naltair` | Altair: program | optional | no | `dbgb-06i.bin`, 1856, `588db84d8c9a1abaae77534321dec8466967eb5f`, `7e5bf42b`, ideal |
| `lcdgames.naltair.lcd` | Altair: drawing of the display | optional | no | `naltair.svg`, 131901, `288aa41bade08c61e0d346b9c1109179564e34ed`, `85811308`, ideal |
| `lcdgames.trshutvoy` | Shuttle Voyage: program | optional | no | `0019_238e`, 4096, `7bb5eb30d569901dce52d777bc01c0979e4afa06`, `8bd0eadd`, ideal |
| `lcdgames.trshutvoy.lcd` | Shuttle Voyage: drawing of the display | optional | no | `trshutvoy.svg`, 221748, `7e2a3a82519f29f7b1b92930604e010b5b9fdb06`, `9e630b4e`, ideal |
| `lcdgames.tigarden` | Thief in Garden: program | optional | no | `0019_238e`, 4096, `7bb5eb30d569901dce52d777bc01c0979e4afa06`, `8bd0eadd`, ideal |
| `lcdgames.tigarden.lcd` | Thief in Garden: drawing of the display | optional | no | `tigarden.svg`, 409134, `5fa4843be61b52660a932e0d1efad403cf12de88`, `628f4aee`, ideal |
| `lcdgames.trsrescue` | Space Rescue: program | optional | no | `0015_224b`, 4096, `2d843b3520de66463e628cea9344a04015d1f5f1`, `f58a3832`, ideal |
| `lcdgames.trsrescue.lcd` | Space Rescue: drawing of the display | optional | no | `trsrescue.svg`, 178760, `9762ebbe4753a3194d7f0844c91addb8e1f8930b`, `40756fd3`, ideal |
| `lcdgames.trthuball` | Thunder Ball: program | optional | no | `0015_236d`, 4096, `2d843b3520de66463e628cea9344a04015d1f5f1`, `f58a3832`, ideal |
| `lcdgames.trthuball.lcd` | Thunder Ball: drawing of the display | optional | no | `trthuball.svg`, 175018, `4cebe3c742c6947c6fddb8a84ae2f7d0cea1b527`, `3404cc1d`, ideal |
| `lcdgames.trsgkeep` | Super Goal Keeper: program | optional | no | `0132_238a`, 1856, `030e18ec05bbc98a474105d8d6f503082ab638cc`, `db80f1ed`, ideal |
| `lcdgames.trsgkeep.lcd` | Super Goal Keeper: drawing of the display | optional | no | `trsgkeep.svg`, 119358, `359fb4eee1cfd85965efd1308f0002ebf38d231a`, `4108349e`, ideal |
| `lcdgames.trspacmis` | Space Mission: program | optional | no | `0126_228b`, 1856, `007d376cfd29574554caa59ed9163178179ae9c5`, `3d319537`, ideal |
| `lcdgames.trspacmis.lcd` | Space Mission: drawing of the display | optional | no | `trspacmis.svg`, 106675, `db08fef21462507a115547ecf8eac38260a0c868`, `45d7b798`, ideal |
| `lcdgames.trspider` | Spider: program | optional | no | `0126_22yc`, 1856, `007d376cfd29574554caa59ed9163178179ae9c5`, `3d319537`, ideal |
| `lcdgames.trspider.lcd` | Spider: drawing of the display | optional | no | `trspider.svg`, 130534, `348c47dbe87ce8537c9b1c91d0d8bbf0809546e8`, `d3f00245`, ideal |
| `lcdgames.trspacadv` | Space Adventure: program | optional | no | `1112_237c.program`, 4096, `1c65f9f8166162c2cd203967ae3d0d49cc14baf7`, `7c863fbc`, ideal |
| `lcdgames.trspacadv.melody` | Space Adventure: melody | optional | no | `1112_237c.melody`, 256, `31b948dbd0fbae3517db505bc58904092c2b077f`, `685a3305`, ideal |
| `lcdgames.trspacadv.lcd` | Space Adventure: drawing of the display | optional | no | `trspacadv.svg`, 117824, `3851eb2221660a33c521bbd3b01d7a76a558d07c`, `5b7c7f28`, ideal |
| `lcdgames.trtreisl` | Treasure Island: program | optional | no | `1113_239b.program`, 4096, `f2725a077cff9dbed9cd324ff802d10dcbdb4451`, `fec16266`, ideal |
| `lcdgames.trtreisl.melody` | Treasure Island: melody | optional | no | `1113_239b.melody`, 256, `17e7a3947a457580efefa544c3132e93e20cbc71`, `2de3f974`, ideal |
| `lcdgames.trtreisl.lcd` | Treasure Island: drawing of the left display | optional | no | `trtreisl_left.svg`, 59803, `fdf8edf7742d2e0d2893e2226872c897e966f64e`, `92f5f11e`, ideal |
| `lcdgames.trtreisl.lcd2` | Treasure Island: drawing of the middle display | optional | no | `trtreisl_middle.svg`, 94316, `0c7932e4ba7a3daba24f0ff385c21035b86f4e23`, `adcf5308`, ideal |
| `lcdgames.trtreisl.lcd3` | Treasure Island: drawing of the right display | optional | no | `trtreisl_right.svg`, 46905, `7469f2d5291f20621dc3f2b7f260cf4b4681f95b`, `26e6b4bd`, ideal |
| `lcdgames.trdivadv` | Diver's Adventure: program | optional | no | `0029_235d`, 4096, `9ac413efedcff8b53b859420c0575c66e7be6e73`, `8977a1cf`, ideal |
| `lcdgames.trdivadv.lcd` | Diver's Adventure: drawing of the display | optional | no | `trdivadv.svg`, 165418, `2318d6973a165eedcd369bd11342eca7efd24c39`, `727040f1`, ideal |
| `lcdgames.trclchick` | Clever Chicken: program | optional | no | `0029_238c`, 4096, `9ac413efedcff8b53b859420c0575c66e7be6e73`, `8977a1cf`, ideal |
| `lcdgames.trclchick.lcd` | Clever Chicken: drawing of the display | optional | no | `trclchick.svg`, 122284, `d3d113c7bcb597fafddb0fab5410808360ad9a4b`, `c8e67d54`, ideal |
| `lcdgames.nummunch` | Electronic Number Muncher: program | optional | no | `772.program`, 4096, `132e7c5c4d69170953b2e51731992d6d6ba829f9`, `2f7ff516`, ideal |
| `lcdgames.nummunch.melody` | Electronic Number Muncher: melody | optional | no | `772.melody`, 256, `dcef5eee15a3f6d21e0db1b8ae3fbddc81633fc8`, `96fe463a`, ideal |
| `lcdgames.nummunch.lcd` | Electronic Number Muncher: drawing of the display | optional | no | `nummunch.svg`, 140704, `3671d0e1b0cc788d74df0c6adb57a01729f66d7c`, `050301d7`, ideal |

## Fluorescent tabletop games (`vfdgames`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vfdgames.bambball` | Dribble Away Basketball: program | optional | no | `hd38750a08`, 2176, `73fe7ca7c6332268a3a9abc5ac88ada2991012fb`, `907fef18`, ideal |
| `vfdgames.bambball.display` | Dribble Away Basketball: drawing of the display | optional | no | `bambball.svg`, 281982, `cc7bd74f805cced9c14faae3cf0e3f2c85a8a001`, `df113d8a`, ideal |
| `vfdgames.bmboxing` | Knock-Em Out Boxing: program | optional | no | `hd38750a07`, 2176, `c5fcdd6bf060c96666354f09f0570c754f6ed4e0`, `7f33e259`, ideal |
| `vfdgames.bmboxing.display` | Knock-Em Out Boxing: drawing of the display | optional | no | `bmboxing.svg`, 257149, `bfbd791c237a89d4021dd81b7f89326cac19ab03`, `f8d38287`, ideal |
| `vfdgames.ufombs` | UFO Master-Blaster Station: program | optional | no | `d552c_017`, 1024, `57db6566916c94325e2b67ccb94b4ea3b233487d`, `0e208cb3`, ideal |
| `vfdgames.ufombs.display` | UFO Master-Blaster Station: drawing of the display | optional | no | `ufombs.svg`, 222402, `221ea9f95af8ff30b0b83440a9f1b5302e25bce6`, `322c12d5`, ideal |
| `vfdgames.ssfball` | Super Star Football: program | optional | no | `d553c_031`, 2048, `9b2c0ae45f1e3535108ee5fef8a9010e00c8d5c3`, `ff5d91d0`, ideal |
| `vfdgames.ssfball.display` | Super Star Football: drawing of the display | optional | no | `ssfball.svg`, 331365, `61ff517c2d766dae49170c807e75f99333cf5c88`, `25685f1f`, ideal |
| `vfdgames.bmsoccer` | Kick The Goal Soccer: program | optional | no | `d552c_043`, 1024, `6ebca7d406e22ff7a8cd529579b55a700da487b4`, `10c2a4ea`, ideal |
| `vfdgames.bmsoccer.display` | Kick The Goal Soccer: drawing of the display | optional | no | `bmsoccer.svg`, 273809, `58a505ed72952ba8e37fa15b493742f6af458eee`, `e9e29724`, ideal |
| `vfdgames.splasfgt` | Space Laser Fight: program | optional | no | `d553c_055`, 2048, `f06cfe567bf6f9ed4dcdc88acdcfad50cd370a02`, `eb471fbd`, ideal |
| `vfdgames.splasfgt.display` | Space Laser Fight: drawing of the display | optional | no | `splasfgt.svg`, 246609, `3bf059397728f6aca211ae55074fc7bc76fb9058`, `df3270cc`, ideal |
| `vfdgames.bmsafari` | Safari: program | optional | no | `d552c_049`, 1024, `019e7ec784e977eba09997fc46af253054fb222c`, `82fa3cbe`, ideal |
| `vfdgames.bmsafari.display` | Safari: drawing of the display | optional | no | `bmsafari.svg`, 275393, `11e5db6d57e2206a18eca11894d91d7ae2d41544`, `a6a91b41`, ideal |
| `vfdgames.bmcfball` | Football Classic: program | optional | no | `d553c_031`, 2048, `9b2c0ae45f1e3535108ee5fef8a9010e00c8d5c3`, `ff5d91d0`, ideal |
| `vfdgames.bmcfball.display` | Football Classic: drawing of the display | optional | no | `bmcfball.svg`, 331365, `588078824e9ce27c397a536a2c6cd2b80142b50c`, `15cbfc6e`, ideal |
| `vfdgames.bgunf` | Gunfighter: program | optional | no | `d553c_084`, 2048, `31a0beaf31b530ec1a7e25b316acdf22f78e4423`, `a924ba9b`, ideal |
| `vfdgames.bgunf.display` | Gunfighter: drawing of the display | optional | no | `bgunf.svg`, 140908, `b30d701bbc89a0c32f640ea734b89070bbfe4820`, `6bbeb80b`, ideal |
| `vfdgames.packmon` | Packri Monster: program | optional | no | `hd38800a27`, 4352, `ac7d3c43667d5720ca513f8ff51d146d9f2af124`, `86e09e84`, ideal |
| `vfdgames.packmon.display` | Packri Monster: drawing of the display | optional | no | `packmon.svg`, 224385, `d31a9ed5bde174df5256a77c9c1cdd6dd3d89c37`, `4fe7f59e`, ideal |
| `vfdgames.bgalaxn` | Galaxian: program | optional | no | `d553c_103`, 2048, `23498346aee1de93f11045a30aa331271052c1f4`, `a6330519`, ideal |
| `vfdgames.bgalaxn.display` | Galaxian: drawing of the display | optional | no | `bgalaxn.svg`, 153620, `1aea3e4c8e17ceee377340e2798799158d90280d`, `6ef7249d`, ideal |
| `vfdgames.bfriskyt` | Frisky Tom: program | optional | no | `hd38800a77`, 4352, `0aaccfec90b66d27dae194d4462d88e654c41578`, `a2445c4f`, ideal |
| `vfdgames.bfriskyt.display` | Frisky Tom: drawing of the display | optional | no | `bfriskyt.svg`, 413553, `8aeb5266401850e5defd69ce08071f0536c043b7`, `8c7e96f9`, ideal |
| `vfdgames.bzaxxon` | Zaxxon: program | optional | no | `hd38800b19`, 4352, `7adf079480ffd3825ad5ae1eaa4d892eecbcc42d`, `4fecb80d`, ideal |
| `vfdgames.bzaxxon.display` | Zaxxon: drawing of the display | optional | no | `bzaxxon.svg`, 521091, `804cabe09d11bf79592e25615fd6914ef0d337d8`, `3df4c10b`, ideal |
| `vfdgames.bcclimbr` | Crazy Climber: program | optional | no | `d553c_170`, 2048, `0f5cc854be7fdf105d9bd2114659d40c65f9d782`, `fc2eabdb`, ideal |
| `vfdgames.bcclimbr.display` | Crazy Climber: drawing of the display | optional | no | `bcclimbr.svg`, 219983, `61495edf276b517118280f6c8bdbf0c812338ba5`, `776a80ad`, ideal |
| `vfdgames.zackman` | Zackman: program | optional | no | `hd38820a49`, 4352, `7fe20e8107361caf9ea657e504be1f8b10b8b03f`, `b97f5ef6`, ideal |
| `vfdgames.zackman.display` | Zackman: drawing of the display | optional | no | `zackman.svg`, 910695, `eec68a9f677e3ae849414278f6461929d77f3169`, `8385497b`, ideal |
| `vfdgames.bpengo` | Pengo: program | optional | no | `hd38820a63`, 4352, `0a322c47b9553a2739a85908ce64b9650cf93d49`, `ebd6bc64`, ideal |
| `vfdgames.bpengo.display` | Pengo: drawing of the display | optional | no | `bpengo.svg`, 565069, `9ed56ff7bfbf70ead9bd7921f46d86f4b96ee9df`, `29ad1525`, ideal |
| `vfdgames.bbtime` | Burger Time: program | optional | no | `hd38820a65`, 4352, `29b6a30ed543688d31ec2aa18f7938fa4eef30b0`, `33611faf`, ideal |
| `vfdgames.bbtime.display` | Burger Time: drawing of the display | optional | no | `bbtime.svg`, 461598, `a5f38cd9c5d5ba9392c5d57ac85ecc2782b6ae7a`, `297f30de`, ideal |
| `vfdgames.bdoramon` | Dokodemo Dorayaki Doraemon: program | optional | no | `hd38800b43`, 4352, `8937e208934b34bd9f49700aa50287dfc8bda76c`, `9387ca42`, ideal |
| `vfdgames.bdoramon.display` | Dokodemo Dorayaki Doraemon: drawing of the display | optional | no | `bdoramon.svg`, 624751, `a9bd544a8753435bdfb8f06285aa799c47c9ff24`, `fc6ae4e4`, ideal |
| `vfdgames.bultrman` | Ultraman Monster Battle: program | optional | no | `hd38800b52`, 4352, `f2ac3b89be8afe6fb65914ccebe1a56316b9472a`, `88d372dc`, ideal |
| `vfdgames.bultrman.display` | Ultraman Monster Battle: drawing of the display | optional | no | `bultrman.svg`, 405725, `193ad1138bc0b8596c42517ade3dd128bacd587e`, `dfbe1dd2`, ideal |
| `vfdgames.machiman` | Machine Man: program | optional | no | `hd38820a85`, 4352, `cab49638a326b031aa548301beb16f818759ef62`, `894b4954`, ideal |
| `vfdgames.machiman.display` | Machine Man: drawing of the display | optional | no | `machiman.svg`, 374093, `beca9bc7fb7ef31cfecdb87b258ff91cee6a05c4`, `41436ebc`, ideal |
| `vfdgames.pairmtch` | Pair Match: program | optional | no | `hd38820a88`, 4352, `5a80b9025aaad2ac0ab0b1436a1355ae8cd3f868`, `ffa35730`, ideal |
| `vfdgames.pairmtch.sound` | Pair Match: the sound processor's program | optional | no | `hd38820a89`, 4352, `556d69e78a0ee1bf766fce16ed58992d7272d57f`, `3533ec56`, ideal |
| `vfdgames.alnattck` | Alien Attack: program | optional | no | `hd38800a25`, 4352, `11e9d5f7b4ae818b077b0ee14a3b43190e20bff3`, `18b50869`, ideal |
| `vfdgames.alnattck.display` | Alien Attack: drawing of the display | optional | no | `alnattck.svg`, 564266, `d8931a9e4faa31de292a57dfae0834da8dd8fc15`, `386bf327`, ideal |
| `vfdgames.cpacman` | Pac-Man: program | **required** | no | `hd38820a29`, 4352, `0ef73132bd41f6ca1e4c001ae19f7f7c97eaa8d1`, `1082d577`, ideal<br>`hd38820a28`, 4352, `f56f1341485ac28ea9e6cc4d162fab18d8a4c977`, `d2ed57e5`, acceptable |
| `vfdgames.cpacman.display` | Pac-Man: drawing of the display | **required** | no | `cpacman.svg`, 359763, `3ddb04f8d0671e1696f0a048c4064d4d9858db59`, `2e078065`, ideal |
| `vfdgames.cdkong` | Donkey Kong: program | optional | no | `hd38820a45`, 4352, `da85d1eb4b048b77f3168630662ab94ec9baa262`, `196b8070`, ideal |
| `vfdgames.cdkong.display` | Donkey Kong: drawing of the display | optional | no | `cdkong.svg`, 359187, `32d77aa05620127e346f07a64f1fe102ecdd960e`, `cc9f4e32`, ideal |
| `vfdgames.cgalaxn` | Galaxian: program | optional | no | `hd38800a70`, 4352, `0f647cb78437d7e62411febf7c9ce3c5b6753a80`, `a4c5ed1d`, ideal |
| `vfdgames.cgalaxn.display` | Galaxian: drawing of the display | optional | no | `cgalaxn.svg`, 712225, `de55011338deca7fb7f1a06040492b897ce2cadb`, `c351da8e`, ideal |
| `vfdgames.cfrogger` | Frogger: program | optional | no | `m58846-701p`, 4096, `7fa53b617f4bb54be32eb209e9b88131e11cb518`, `ba52a242`, ideal |
| `vfdgames.cfrogger.display` | Frogger: drawing of the display | optional | no | `cfrogger.svg`, 786254, `d1b3f504a649c29b2f47ee1715d47dfd0f3eca05`, `1d63f0ad`, ideal |
| `vfdgames.cmspacmn` | Ms. Pac-Man: program | optional | no | `hd38820a61`, 4352, `9d6ff3f49b4cdaee5c9e238c1ed638bfb9b99aa7`, `76276318`, ideal |
| `vfdgames.cmspacmn.display` | Ms. Pac-Man: drawing of the display | optional | no | `cmspacmn.svg`, 849283, `8bb27f23e3dbecbb4c6d31553732cfdc850da067`, `73e192cb`, ideal |
| `vfdgames.egalaxn2` | Galaxian 2: program | optional | no | `hd38820a13`, 4352, `4a185bc57ea03fe64f61f7db4da37b16eeb0cb54`, `112b721b`, ideal |
| `vfdgames.egalaxn2.display` | Galaxian 2: drawing of the display | optional | no | `egalaxn2.svg`, 507935, `0009ea1a4c82041eec8168dff6181670edcac581`, `e6df6664`, ideal |
| `vfdgames.epacman2` | Pac Man 2: program | optional | no | `hd38820a23`, 4352, `509bdd02be915089e13769f22a08e03509f03af4`, `6eab640f`, ideal |
| `vfdgames.epacman2.display` | Pac Man 2: drawing of the display | optional | no | `epacman2.svg`, 262468, `636eed1ff8fd0371a720c31bbf24b27117f620ac`, `95aeee41`, ideal |
| `vfdgames.epacman2r` | Pac Man 2, red Pac Man: program | optional | no | `hd38820a23`, 4352, `509bdd02be915089e13769f22a08e03509f03af4`, `6eab640f`, ideal |
| `vfdgames.epacman2r.display` | Pac Man 2, red Pac Man: drawing of the display | optional | no | `epacman2r.svg`, 262471, `7de4f2836ad03c99fc36b59ada08aff44322beb3`, `3bf12392`, ideal |
| `vfdgames.einvader2` | Super Space Invader 2: program | optional | no | `inv2_hd38800a31`, 4352, `41d86696e518ea071e75ed37d5dc63c0408c262e`, `10e39521`, ideal |
| `vfdgames.einvader2.display` | Super Space Invader 2: drawing of the display | optional | no | `einvader2.svg`, 217430, `4af77438e1e00e344966a289dab633903e9c6843`, `31badc0c`, ideal |
| `vfdgames.eturtles` | Turtles: program | optional | no | `hd38820a43`, 4352, `d1c0fb14ea7081def53b1174964b39eed1e5d5e6`, `446aa4e2`, ideal |
| `vfdgames.eturtles.sound` | Turtles: the sound processor's program | optional | no | `cop411l-ked_n`, 512, `a53d24d62195bfbceff2e4a43199846e0950aef6`, `503d26e9`, ideal |
| `vfdgames.eturtles.display` | Turtles: drawing of the display | optional | no | `eturtles.svg`, 1027549, `039be17b2df4beecab637cebbe48c3e3b3c2797e`, `34c16de6`, ideal |
| `vfdgames.estargte` | Stargate: program | optional | no | `hd38820a42`, 4352, `0da32149790fa5f16097338fc80536b462169e0c`, `5f6d55a6`, ideal |
| `vfdgames.estargte.sound` | Stargate: the sound processor's program | optional | no | `cop411l-kec_n`, 512, `65b8b24d38678c3fa970bfd639e9449a75a28927`, `fbd3c2d3`, ideal |
| `vfdgames.estargte.display` | Stargate: drawing of the display | optional | no | `estargte.svg`, 462205, `905ae1285eb7d789f9887054192be6e954de3eab`, `e67defb1`, ideal |
| `vfdgames.einspace` | Invader From Space: program | optional | no | `d552c_054`, 1024, `f20edb5458e54d2f6d4e45e5d59efd87e05a6f3f`, `913d9c13`, ideal |
| `vfdgames.einspace.display` | Invader From Space: drawing of the display | optional | no | `einspace.svg`, 110894, `847621c7d6c10b254b715642d63efc9c30a701c1`, `1ec324b8`, ideal |
| `vfdgames.galaxy2` | Galaxy II: program | optional | no | `d553c_153.s01`, 2048, `72d50647701cb4bf85ea947a149a317aaec0f52c`, `70d552b3`, ideal |
| `vfdgames.galaxy2.display` | Galaxy II: drawing of the display | optional | no | `galaxy2d.svg`, 325057, `526d90762fc27e441d872e03d07d80dd727777a6`, `c5e5a09d`, ideal |
| `vfdgames.galaxy2b` | Galaxy II, earlier display: program | optional | no | `d553c_153.s01`, 2048, `72d50647701cb4bf85ea947a149a317aaec0f52c`, `70d552b3`, ideal |
| `vfdgames.galaxy2b.display` | Galaxy II, earlier display: drawing of the display | optional | no | `galaxy2b.svg`, 266375, `f6f08f2988c3069c447727841e75cc0b11e9e4f8`, `6c758744`, ideal |
| `vfdgames.astrocmd` | Astro Command: program | optional | no | `d553c_202.s01`, 2048, `6246d561c2df1f2124575d2ca671ef85b1819edd`, `b4b34883`, ideal |
| `vfdgames.astrocmd.display` | Astro Command: drawing of the display | optional | no | `astrocmd.svg`, 335380, `8a8c27a4442c94f3fff82206aa48fe76e2952064`, `950af2c4`, ideal |
| `vfdgames.edracula` | Dracula: program | optional | no | `d553c_206.s01`, 2048, `c1c89ed5dd4bb1e6e98462dc8fa5af2aa48d8ede`, `b524857b`, ideal |
| `vfdgames.edracula.display` | Dracula: drawing of the display | optional | no | `edracula.svg`, 793604, `8c2194824cd537073c9757207f671c35bc8614f3`, `062bd9b0`, ideal |
| `vfdgames.ghalien` | Heiankyo Alien: program | optional | no | `hd38800a04`, 4352, `9f1029c5c479f78350952c4f18747341ba5ea7a0`, `019c3328`, ideal |
| `vfdgames.ghalien.display` | Heiankyo Alien: drawing of the display | optional | no | `ghalien.svg`, 462751, `f3c2fa9ab9df9af038400a4fcfb2e9901eea6437`, `d5f2c87d`, ideal |
| `vfdgames.gckong` | Crazy Kong: program | optional | no | `hd38800b01`, 4352, `37bb5784383daab672ed1e0e2362c7a40d8d9b3f`, `d5a2cca3`, ideal |
| `vfdgames.gckong.display` | Crazy Kong: drawing of the display | optional | no | `gckong.svg`, 346544, `654b170f276e58f9a13d3a873efc12b574e377cf`, `a0885a76`, ideal |
| `vfdgames.gscobra` | Super Cobra: program | optional | no | `hd38820a32`, 4352, `91dd280e4108fad7ba99191355364bd3217b9d17`, `7bbd130f`, ideal |
| `vfdgames.gscobra.display` | Super Cobra: drawing of the display | optional | no | `gscobra.svg`, 232919, `042d5490f6fa26e3c7071f05ac88c53163b9ffca`, `c0fb4e67`, ideal |
| `vfdgames.gjungler` | Jungler: program | optional | no | `m58846-702p`, 4096, `3389bc115d1df8d01a30611fa9e95a900d32b29b`, `94ab7060`, ideal |
| `vfdgames.gjungler.display` | Jungler: drawing of the display | optional | no | `gjungler.svg`, 419707, `e25002377a6eab25607949b6cc49894fbdaa44a9`, `c43d55d7`, ideal |
| `vfdgames.gdigdug` | Dig Dug: program | optional | no | `hd38820a69`, 4352, `8a15d00c4aa66e870cadde33148426463560d2e6`, `501165a9`, ideal |
| `vfdgames.gdigdug.display` | Dig Dug: drawing of the display | optional | no | `gdigdug.svg`, 809074, `4af095cd61351348ab4b2358f134fe9161e9d626`, `0a311f63`, ideal |
| `vfdgames.mwcbaseb` | World Championship Baseball: program | optional | no | `hd38820a09`, 4352, `69e0a867fdcf07b454b1faf835e576ae782432c0`, `25ba7dc0`, ideal |
| `vfdgames.mwcbaseb.display` | World Championship Baseball: drawing of the display | optional | no | `mwcbaseb.svg`, 178441, `2de0f75d06714fe5e223f3221cfeaac213c41ca7`, `5522a567`, ideal |
| `vfdgames.msthawk` | Star Hawk: program | optional | no | `hd38800a73`, 4352, `465f06b02e2e7d2277218fd447830725790a816c`, `a4f9a523`, ideal |
| `vfdgames.msthawk.display` | Star Hawk: drawing of the display | optional | no | `msthawk.svg`, 191888, `23afe1a7413ce552fb74cee61dce90f7bc92a8f3`, `67ab8dec`, ideal |
| `vfdgames.pbqbert` | Q*Bert: program | optional | no | `hd38820a70`, 4352, `0617a80ef7fe188ea221de32e760d45fd4318c67`, `be7c80b4`, ideal |
| `vfdgames.pbqbert.display` | Q*Bert: drawing of the display | optional | no | `pbqbert.svg`, 456572, `26030c05b9b8c1f62050a77a26be84681ff5bdf7`, `87845a8b`, ideal |
| `vfdgames.tccombat` | Cosmic Combat: program | optional | no | `d552c_042`, 1024, `a267be8e43b7740758eb0881b655b1cc8aec43da`, `d7b5cfeb`, ideal |
| `vfdgames.tccombat.display` | Cosmic Combat: drawing of the display | optional | no | `tccombat.svg`, 210933, `f479b9667d0169e383a8513cff6be948fe87cc13`, `73b4e4da`, ideal |
| `vfdgames.tmtennis` | Tennis: program | optional | no | `d552c_048`, 1024, `4d427d4dbeed901770c682338867f58c7b54eee3`, `78702003`, ideal |
| `vfdgames.tmtennis.display` | Tennis: drawing of the display | optional | no | `tmtennis.svg`, 204490, `d59962245107da28047d6e1dfab00fe9b398c3d0`, `b000e7cb`, ideal |
| `vfdgames.tmtron` | Tron: program | optional | no | `hd38800a88`, 4352, `d6f747a59356526698784047bcfdbb59e79b9a23`, `33db9670`, ideal |
| `vfdgames.tmtron.display` | Tron: drawing of the display | optional | no | `tmtron.svg`, 384163, `87769420e8597fe5109f4011353334c57967084a`, `16325e35`, ideal |
| `vfdgames.kingman` | Kingman: program | optional | no | `hd38800b23`, 4352, `660610d92ae7e5f92bddf5a3bcc2296b2ec3946b`, `f8dfe14f`, ideal |
| `vfdgames.kingman.display` | Kingman: drawing of the display | optional | no | `kingman.svg`, 396312, `af679a5d487248a17f2d2d2a8953d2165eca346e`, `025f8b94`, ideal |
| `vfdgames.tmpacman` | Pac Man: program | optional | no | `d553c_160`, 2048, `e3122be1873ce76a4067386bf250802776f0c2f9`, `b21a8af7`, ideal |
| `vfdgames.tmpacman.display` | Pac Man: drawing of the display | optional | no | `tmpacman.svg`, 230222, `c3c88cb4a01a70b450fbef7e51eaeb2ffed7dc66`, `824160e5`, ideal |
| `vfdgames.tmscramb` | Scramble: program | optional | no | `d553c_192`, 2048, `a7771e934bf8268c83f38c7ec0acc668836e0939`, `00fcc501`, ideal |
| `vfdgames.tmscramb.display` | Scramble: drawing of the display | optional | no | `tmscramb.svg`, 243853, `045a661dd5f8af1833fd17210fba398ec2805b41`, `0c506407`, ideal |
| `vfdgames.tcaveman` | Caveman: program | optional | no | `d553c_209`, 2048, `2fb12b60410f5567c5e3afab7b8f5aa855d283be`, `d230d4b7`, ideal |
| `vfdgames.tcaveman.display` | Caveman: drawing of the display | optional | no | `tcaveman.svg`, 306924, `a42506d8f82ccad7598f91603e3b264ce700ca1e`, `4e214216`, ideal |
| `vfdgames.alnchase` | Alien Chase: program | optional | no | `d553c_258`, 2048, `6a20aaacc9748f0e0335958f3cea482e36153704`, `c5284ff5`, ideal |
| `vfdgames.alnchase.display` | Alien Chase: drawing of the display | optional | no | `alnchase.svg`, 576555, `087e2fd66e978f9b3b10401dd0935b4b28a7823f`, `b2c1734b`, ideal |
| `vfdgames.vinvader` | Invaders: program | optional | no | `hd38750a45`, 2176, `70238c6c40c3d513f8eced1cb81bdd4dbe12f16c`, `32de6056`, ideal |
| `vfdgames.vinvader.display` | Invaders: drawing of the display | optional | no | `vinvader.svg`, 166391, `323efa378cd47297b55be5d93b130bb8f955fbe9`, `baa5595a`, ideal |

## Mattel Electronics handheld games (`b6000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `b6000.mfootb` | Football: program | **required** | no | `b6100eb`, 896, `667ff6cabced89ef4ad848b73d66a06526edc5e6`, `5b27620f`, ideal |
| `b6000.autorace` | Auto Race: program | optional | no | `b6000ca`, 512, `aa5d0b46a08e2460081d4148cf254dc5ec53817e`, `a112c928`, ideal |
| `b6000.misatk` | Missile Attack: program | optional | no | `b6001ea`, 512, `6f33f57ea312cb2018fb59f72eaff3a9642e74a2`, `56564b79`, ideal |
| `b6000.mbaseb` | Baseball: program | optional | no | `b6101-12`, 896, `cd43126db7c6262f659f325aa58420e1a8a1a659`, `7720ddcc`, ideal |
| `b6000.gravity` | Gravity: program | optional | no | `b6102-11`, 896, `593224d3a2a5b6022f0d73b6e6fb9093d2d54f68`, `532f332e`, ideal |

## Electronic games on NEC's uCOM-4 (`ucom4`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ucom4.grobot9` | Game Robot 9: program | **required** | no | `ttgr-511`, 2048, `55ae7e23f6dd46cc6e1a65839327726678410c3a`, `1f25b2bb`, ideal |
| `ucom4.tactix` | Tactix: program | optional | no | `d557lc_512`, 2048, `15a5de28a3c03e6894d29c56b5b424983569ccf2`, `1df738cb`, ideal |
| `ucom4.ctntune` | Name That Tune: program | optional | no | `d557lc_513`, 2048, `32b8fc8cb92fc1fd27da9148788a09d3bcd46a92`, `cd85ee23`, ideal |
| `ucom4.mvbfree` | Mini-Vid: Break Free: program | optional | no | `d553c_049`, 2048, `97887e486fa29b1fc4a5a40cacf3c960f67aacbf`, `d64a8399`, ideal |
| `ucom4.efball` | Electronic Football: program | optional | no | `d553c_080`, 2048, `6cc98074dae9361fa8c0ed6501b6a57ad325ccbd`, `54c1027f`, ideal |

## Electronic games on National's COP400 (`cop400`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cop400.h2hbaskbc` | Head to Head Basketball (slower): program | **required** | no | `cop420l-nmy`, 1024, `acdb869b65d49b3b9855a557ed671cbbb0f61e2c`, `87152509`, ideal |
| `cop400.h2hhockeyc` | Head to Head Hockey (slower): program | optional | no | `cop420l-nmy`, 1024, `acdb869b65d49b3b9855a557ed671cbbb0f61e2c`, `87152509`, ideal |
| `cop400.h2hsoccerc` | Head to Head Soccer: program | optional | no | `cop420l-nmy`, 1024, `acdb869b65d49b3b9855a557ed671cbbb0f61e2c`, `87152509`, ideal |
| `cop400.mbaskb2` | Basketball 2: first program | optional | no | `cop420l_nmp`, 1024, `e96435bd1d0b2bea5140efdfe21f4684f2525075`, `afc44378`, ideal |
| `cop400.mbaskb2.second` | Basketball 2: second program | optional | no | `cop420l_nmq`, 1024, `3f711d8b7c7c5dd13c68bf1ef980d2f784b748f4`, `70943f6f`, ideal |
| `cop400.msoccer2` | Soccer 2: first program | optional | no | `cop420l_nnm`, 1024, `525486e8a18ec6132e53f9be582b2667172230a9`, `c9169aca`, ideal |
| `cop400.msoccer2.second` | Soccer 2: second program | optional | no | `cop420l_nnk`, 1024, `5d269816248319a2bca1708d5022af455d52682d`, `a84dd5f4`, ideal |
| `cop400.lafootb` | Look Alive! Football: program | optional | no | `cop421l_hcj`, 1024, `7a39f5a5f10b8a2bd72da3ff3f3fcfaad35ead5f`, `a9cc1e94`, ideal |
| `cop400.ctstein` | Einstein: program | optional | no | `cop421-nez_n`, 1024, `b2b74891d36813d9a1eefd56a925054997c4b7f7`, `16148e03`, ideal |
| `cop400.lchicken` | I Took a Lickin' From a Chicken: program | optional | no | `cop421-njc_n`, 1024, `9714327518f65ebefe38ac7911bed2b9b9c77307`, `319e7985`, ideal |
| `cop400.funjacks` | Funtronics: Jacks: program | optional | no | `cop410l_b_ngs`, 512, `f116cc27ae721b3a3e178fa13765808bdc275663`, `863368ea`, ideal |
| `cop400.funrlgl` | Funtronics: Red Light Green Light: program | optional | no | `cop410l_b_nhz`, 512, `f0bc8125d922949e0d7ab1ba89c805a836d20e09`, `4065c3ce`, ideal |
| `cop400.funtag` | Funtronics: Tag: program | optional | no | `cop410l_b_gtj`, 512, `34e5f39e32f220007d353c93787c1a6d117592c1`, `ce565da6`, ideal |
| `cop400.minspace` | Invasion From Space: program | optional | no | `cop421_us4345764`, 1024, `4e5fd566a5a26c066cc14623a9bd01e109ebf797`, `0068c3a3`, ideal |
| `cop400.plus1` | Plus One: program | optional | no | `cop410l_b_nne`, 512, `8e7284b526dc6b99b9d921c9ad608972a761dc36`, `dbde3864`, ideal |
| `cop400.lightfgt` | Lightfight: program | optional | no | `cop421l-hla_n`, 1024, `2328cbb195faf93c575f3afa3a1fe0079180edd7`, `aceb2d65`, ideal |
| `cop400.bshipg` | Electronic Battleship: program | optional | no | `cop420-jwe_n`, 1024, `34931463b806b48dce4f8ae2361512510bae0ebf`, `5ea8111a`, ideal |
| `cop400.lilcomp` | My Little Computer: program | optional | no | `cop444l_1066666`, 2048, `2c38c2f0bd4222166298a50dec88339b06362005`, `fb4674d2`, ideal |
| `cop400.mdallas` | Dalla$: program | optional | no | `cop444l-hyn_n`, 2048, `778d24512180892f58c49df3c72ca77b2618d63b`, `7848b78c`, ideal |
| `cop400.copspa` | COPS Pocket Assistant: program | optional | no | `cop444l-jxy_n`, 2048, `d557a5ede206fa0dff7b549acef9e0ef48e48c8a`, `8e5da5d2`, ideal |
| `cop400.dimension` | The Dimension: program | optional | no | `nmc27c16q`, 2048, `f593b7bcd1b0217d3b7bce23a58271e651aa7b2e`, `9123e684`, ideal |
| `cop400.solution` | The Solution: program | optional | no | `etc2716q`, 2048, `6d505fdc94028cbdf6445df9e9451156a9d5f372`, `cf990f88`, ideal |
| `cop400.einvaderc` | Space Invader (grey case): program | optional | no | `copl444-hrz_n_inv_ii`, 2048, `0e92ab0517f7b7687293b189d30d57110df20fe0`, `76400f38`, ideal |
| `cop400.qkracera` | QuizKid Racer (later chip): program | optional | no | `cop420-npg_n`, 1024, `23d1a1819e6ba552d8da83da2948af1cf5b13d5b`, `17f8e538`, ideal |
| `cop400.comparca` | Computerized Arcade (later chip): program | optional | no | `cop421-upg_n.ic1`, 1024, `68bc84a108476c41f91b882d24cb516ba72a8d99`, `dcaf8655`, ideal |

## Electronic games on General Instrument's PIC (`pic165x`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pic165x.touchme` | Touch Me: program | **required** | no | `pic_1655a-053`, 1024, `53ffe111d43db1c110847590350ef62f02ed5e0e`, `f0858f0a`, ideal |
| `pic165x.maniac` | Maniac: program | optional | no | `pic_1655a-036`, 1024, `e97ae44d3c1e74c7e1024bb0bdab03eecdc9f827`, `a96f7011`, ideal |
| `pic165x.flash` | Flash: program | optional | no | `pic_1655a-078`, 1024, `57ac4620d87492280ab8cf69c148f98e38ecedc4`, `bf780733`, ideal |
| `pic165x.matchme` | Match Me: program | optional | no | `pic_1655a-049`, 1024, `57cbac18baa201927e99cd69cc2ffda4d2e642bb`, `fa3f4805`, ideal |
| `pic165x.melodym` | Melody Madness: program | optional | no | `pic_1655a-094`, 1024, `20e326085878f69a9d4ef1651ef4443f27188567`, `6d35bd7b`, ideal |
| `pic165x.leboom` | Le Boom: program | optional | no | `pic_1655a-061`, 1024, `e3795b347fd5df9de084da36e33f6b70fbc0b0ae`, `5880eea1`, ideal |
| `pic165x.sfxphasor` | Sound FX Phasor: program | optional | no | `pic_1655a-522`, 1024, `49b089681149254041c14a740cad19a619725c3c`, `0af77e83`, ideal |
| `pic165x.rockpin` | Rocket Pinball: program | optional | no | `pic_1650a-110_69-11397`, 1024, `952feaff70fde53a9eda84c54704520d50749e78`, `d5396e77`, ideal |
| `pic165x.hccbaskb` | Half Court Computer Basketball: program | optional | no | `69-11557`, 1024, `1933f87f82c4c53f953534dba7757c9afc52d5bc`, `56e81079`, ideal |
| `pic165x.drdunk` | Dr. Dunk: program | optional | no | `pic_1655a-051`, 1024, `7055e32846c913e68f7d35f279cd537f6325f4f2`, `92534b40`, ideal |
| `pic165x.ttfball` | Football (1655A-033): program | optional | no | `pic_1655a-033`, 1024, `f7fe464663c56e2181a31a1dc5f1f5239df57bed`, `2b500501`, ideal |
| `pic165x.ttfballa` | Football (1655-024): program | optional | no | `pic_1655-024`, 1024, `ef72759f20b5a99e0366863caad1e26be114263f`, `9091102f`, ideal |
| `pic165x.us2pfball` | Electronic 2-Player Football: program | optional | no | `pic_1650a-144`, 1024, `33f89c79e7e090710681dffe09eddaf66b5cb794`, `ef3677c9`, ideal |

## Electronic games on National's MM5799 (`mm5799`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mm5799.mbaskb` | Basketball: program | **required** | no | `mm4799_c_ncx`, 1536, `04708c043a763bf92d765095e9551388a1d967e8`, `d0e5fce1`, ideal |
| `mm5799.mbaskb.figures` | Basketball: figures of the display | **required** | no | `mm5799_common1_output.pla`, 254, `4f1e1977e96e53d1d716b7785c4c3971ed9ff65b`, `c8d225f1`, ideal |
| `mm5799.msoccer` | Soccer: program | optional | no | `mm4799_c_ndc`, 1536, `6b3d58f633b4b36f533e9a3b3ca091b2e5ea5018`, `4b5ce604`, ideal |
| `mm5799.msoccer.figures` | Soccer: figures of the display | optional | no | `mm5799_common1_output.pla`, 254, `4f1e1977e96e53d1d716b7785c4c3971ed9ff65b`, `c8d225f1`, ideal |
| `mm5799.mhockey` | Hockey: program | optional | no | `mm4799_c_nfr`, 1536, `e6c81572f47d93f4c13472f477aac67e05841976`, `979e5c5b`, ideal |
| `mm5799.mhockey.figures` | Hockey: figures of the display | optional | no | `mm5799_common1_output.pla`, 254, `4f1e1977e96e53d1d716b7785c4c3971ed9ff65b`, `c8d225f1`, ideal |
| `mm5799.mhockeya` | Hockey (Canada and Europe): program | optional | no | `mm4799_c_ndc`, 1536, `6b3d58f633b4b36f533e9a3b3ca091b2e5ea5018`, `4b5ce604`, ideal |
| `mm5799.mhockeya.figures` | Hockey (Canada and Europe): figures of the display | optional | no | `mm5799_common1_output.pla`, 254, `4f1e1977e96e53d1d716b7785c4c3971ed9ff65b`, `c8d225f1`, ideal |
| `mm5799.qkracer` | QuizKid Racer: program | optional | no | `mm4799_c_duz`, 1536, `809e902a11e23bed010ac795ab8dc50e5c1869dc`, `8b484d2a`, ideal |
| `mm5799.qkracer.figures` | QuizKid Racer: figures of the display | optional | no | `mm5799_qkracer_output.pla`, 254, `e3321d5cc4ecef363df7ef94f47e860c7a6d8c7e`, `f095fc51`, ideal |
| `mm5799.qkspeller` | QuizKid Speller: program | optional | no | `mm4799_c_ndf`, 1536, `78eb79dcc414ed2a955450ffb3be431ecc2edb0c`, `0f497a12`, ideal |
| `mm5799.qkspeller.figures` | QuizKid Speller: figures of the display | optional | no | `mm5799_common1_output.pla`, 254, `4f1e1977e96e53d1d716b7785c4c3971ed9ff65b`, `c8d225f1`, ideal |
| `mm5799.cambrp` | Cambridge Programmable: program | optional | no | `mm5799nbp_n`, 1536, `04b7bf24e994cd453584d233405621f8110feded`, `f4e9063b`, ideal |
| `mm5799.cambrp.figures` | Cambridge Programmable: figures of the display | optional | no | `mm5799_cambrp_output.pla`, 254, `acd77c066a7b7d18c3ea10f137a45ab83d1c53e1`, `eb882256`, ideal |

## Wildfire (`amis2000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `amis2000.wildfire` | Wildfire: program | **required** | no | `us4334679`, 1536, `1e00ddd402acfc2cc267c34eed4b89d863e2144f`, `84ac0f1f`, ideal |

## Scrabble Lexor (`mb8841`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mb8841.scrablex` | Scrabble Lexor: program | **required** | no | `mb8841_320m`, 2048, `44e385225c5e8818ed93c3654a294aa412042e34`, `bef4ab5a`, ideal |

## Adventure Vision (`advision`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `advision.bios` | The 8048's ROM | **required** | no | `ins8048-11kdp_n.u5`, 1024, `bf7b0663e9125c9bfb950232eab627d9dbda8460`, `279e33d1`, ideal |
| `advision.sound` | The sound processor's ROM | **required** | no | `cop411l-kcn_n.u8`, 512, `8b6f8c30dd3e9d8e43f1ea20fba2361b383790eb`, `81e95975`, ideal |

## K-2-8 (`k28`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `k28.program` | Program of the TMS1400 | **required** | no | `mp7324`, 4096, `d649b6477ea8634b3a3ba34dde7e5e913855801f`, `8d304cf2`, ideal |
| `k28.outputs` | Output array of the TMS1400 | **required** | no | `tms1400_k28_output.pla`, 557, `3fe5819c138a90e7fc12817415f2622ca81b40b2`, `3a5c7005`, ideal |
| `k28.display` | Program of the SMC1112, for the display | **required** | no | `smc1112_d2n0`, 2048, `a0b0280920bf0ac02a1aaf02d534dddbae829433`, `e985fd67`, ideal |
| `k28.speech` | Speech ROM | **required** | no | `cm62084`, 16384, `96fa484c392c451599bc083b8376cad9c998df7d`, `cd1376f7`, ideal |

## K-2-8 of 1981 (`k28o`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `k28o.program` | Program of the 8021 | **required** | no | `p8021_7-230-itl`, 1024, `fac98ce652340ffb2d00952697c3a9ce75393fa4`, `15536d20`, ideal |
| `k28o.speech.1` | First speech ROM | **required** | no | `cm62050u`, 16384, `e22435568ed11c6516a3b4008131f99cd4e47aa9`, `6afb8645`, ideal |
| `k28o.speech.2` | Second speech ROM | **required** | no | `cm62051u`, 16384, `831be669423ba60c7f85a896b4b09a1295478bd9`, `0fa61baa`, ideal |
| `k28o.phonemes` | Phonemes of the Votrax SC-01-A | **required** | no | `sc01a.bin`, 512, `1d6da90b1807a01b5e186ef08476119a862b5e6d`, `fc416227`, ideal |

## Electronic games on Matsushita's MN1400 (`mn1400`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mn1400.compperf` | Computer Perfection: program | **required** | no | `mn1400ml`, 1024, `f6281bb5a5a7ffeead107681d68b66a4844e93ad`, `8d5ab2af`, ideal |
| `mn1400.compperf.outputs` | Computer Perfection: what the D outputs show for a digit | **required** | no | `mn1400_common1_output.pla`, 428, `4fe65af8ee798490ed0bbe6a77d61713a2fb28b4`, `07489d8b`, ideal |
| `mn1400.tmbaskb` | Basketball: program | optional | no | `tomy_basket_mn9008`, 1024, `17855397cf05963c1381191cd4731860b8e180a8`, `25be3560`, ideal |
| `mn1400.tmbaskb.outputs` | Basketball: what the D outputs show for a digit | optional | no | `mn1400_common1_output.pla`, 428, `4fe65af8ee798490ed0bbe6a77d61713a2fb28b4`, `07489d8b`, ideal |
| `mn1400.scrablexa` | Scrabble Lexor (MN1405): program | optional | no | `mn1405ms`, 2048, `b319cb0f0539e7516bb28f1182665b05b7dd16b1`, `d6d61d03`, ideal |
| `mn1400.scrablexa.outputs` | Scrabble Lexor (MN1405): what the D outputs show for a digit | optional | no | `mn1400_scrablexa_output.pla`, 428, `cf19be34391dae0a8aacc7be53f2a3415fed3108`, `555fe168`, ideal |

## ET-3400 (`et3400`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `et3400.monitor` | Monitor | **required** | no | `ET-3400 monitor`, 1024, `38b655de7393d7a92b08276f7c14a99eaa2a4a9f`, `2eff1f58`, ideal<br>`ET-3400A monitor (444-76)`, 2048, `e34cf4a92e3732ea7e6292762d96e880bbc86f22`, ideal |

## Pyldin-601 (`pyldin`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pyldin.bios` | BIOS (601) | **required** | no | `Pyldin-601 BIOS`, 4096, `d8ca92aea0eb283e8d7779cb976bcdfa03e81aea`, `41fe4c4b`, ideal |
| `pyldin.video` | Characters (601) | **required** | no | `Pyldin-601 characters`, 2048, `eb1cfc139858abd0aedbbf3d523f8ba55d27a11d`, `1c23ba43`, ideal |
| `pyldin.keyboard` | Keys | **required** | no | `Pyldin-601 keys`, 2048, `875adaef53bc37e92ad0b6b6ee3d8fd28344d358`, `41fbe5ca`, ideal |
| `pyldin.bios_a` | BIOS (601A) | optional | no | `Pyldin-601A BIOS`, 4096, `884d59abd5fa5af1295d1b5a53693facc7945b63`, `e018b11e`, ideal |
| `pyldin.video_a` | Characters (601A) | optional | no | `Pyldin-601A characters`, 4096, `d39d15969a08bdb768d08bea4ec9a9cb498232fd`, `00fa4077`, ideal |
| `pyldin.rom0` | ROM disk 0 | optional | no | `ROM disk 0`, 65536, `ee5b4ee5b513c4a0204da751e53d63b8c6c0aab9`, `60103920`, ideal |
| `pyldin.rom1` | ROM disk 1 | optional | no | `ROM disk 1`, 65536, `dd09e4ba35b8d1a6f60e6e262aaf2f156367e385`, `cb4a9b22`, ideal |
| `pyldin.rom2` | ROM disk 2 | optional | no | `ROM disk 2`, 32768, `c02ad1f2a6f484cd9d178d8b060c21c0d4e53442`, `0b7684bf`, ideal |
| `pyldin.rom3` | ROM disk 3 | optional | no | `ROM disk 3`, 32768, `96e6bb9ffd66f81fca63bf7491fbba81c4ff1fd2`, `e4a86dfa`, ideal |
| `pyldin.rom4` | ROM disk 4 | optional | no | `ROM disk 4`, 32768, `022db11fdcf8db81ce9efd9cd9fa50ebca88e79e`, `d88ac21d`, ideal |

## Horizon (`horizon`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `heathkit.h19_program` | Heathkit H19: terminal program | **required** | no | `Heath 444-46`, 4096, `fb4093d5b763be21a9580a0defebed664b1f7a7b`, `f4447da0`, ideal |
| `heathkit.h19_font` | Heathkit H19: characters | **required** | no | `Heath 444-29`, 2048, `130fb4ea8754106340c318592eec2d8a0deaf3d0`, `d595ac1d`, ideal |
| `heathkit.h19_keys` | Heathkit H19: keyboard | **required** | no | `Heath 444-37`, 2048, `df49ce64ae48652346a91648c58178a34fb37d3c`, `5c3e6972`, ideal |
| `horizon.prom` | Horizon: the disk controller's PROM | **required** | no | `MDS-A-D DPGM`, 256, `bf1552c4818f30473798af4f54e65e1957e0db48`, `7aafa134`, ideal |
| `horizon.prom_single` | Horizon: the single density disk controller's PROM | optional | no | `MDS-A`, 256, `875e42942d639b972252b87d86c3dc2133304967`, `754e53e5`, ideal |

## Poly-88 (`poly88`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `poly88.monitor` | Monitor | **required** | no | `Poly-88 monitor 4.0`, 1024, `c6cf4b89bdde200813d34aab08150d5f3025ce33`, `0baa1a4c`, ideal |
| `poly88.rom2` | Tiny BASIC, first ROM | optional | no | `Tiny BASIC 1`, 1024, `bc606c58ef5f046200bdf402eda66ec070464306`, `ec22740e`, ideal |
| `poly88.rom3` | Tiny BASIC, second ROM | optional | no | `Tiny BASIC 2`, 1024, `eb6fb0356d2fb153111cfddf39eab10253cb4c53`, `f2619232`, ideal |
| `poly88.disk1` | Poly-8813 disk system, first ROM | optional | no | `Poly-8813 disk system, 0400`, 1024, `228eb54b9f62649b3b674e9f1bf21f2981e12c03`, `7011f3a3`, ideal |
| `poly88.disk2` | Poly-8813 disk system, second ROM | optional | no | `Poly-8813 disk system, 0800`, 1024, `767f2111b4eb856a077b1b4afe9209aca3866e52`, `9f7570e2`, ideal |
| `poly88.characters` | Characters (MCM6571) | **required** | no | `MCM6571`, 2048, `7b9fee0c8ef2605b85d12b6d9fe8feb82418c63a`, `5a25144b`, ideal |

## Cromemco SCC (`cromemco`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `heathkit.h19_program` | Heathkit H19: terminal program | **required** | no | `Heath 444-46`, 4096, `fb4093d5b763be21a9580a0defebed664b1f7a7b`, `f4447da0`, ideal |
| `heathkit.h19_font` | Heathkit H19: characters | **required** | no | `Heath 444-29`, 2048, `130fb4ea8754106340c318592eec2d8a0deaf3d0`, `d595ac1d`, ideal |
| `heathkit.h19_keys` | Heathkit H19: keyboard | **required** | no | `Heath 444-37`, 2048, `df49ce64ae48652346a91648c58178a34fb37d3c`, `5c3e6972`, ideal |
| `cromemco.mcb216r0` | MCB-216: first ROM | **required** | no | `MCB-216: first ROM`, 2048, `9fb8fdbcb8d31bd3304a0b3339c7f423188e9d37`, `86d20cea`, ideal |
| `cromemco.mcb216r1` | MCB-216: second ROM | **required** | no | `MCB-216: second ROM`, 2048, `3eadd4a5d65726f767742deb4b51a97df813f37d`, `68a25b2c`, ideal |
| `cromemco.cb308r0` | CB-308: first ROM | optional | no | `CB-308: first ROM`, 1024, `3071e2ab7fc6b2ca889e4fb5cf7cc9ee8fbe53d3`, `62f50531`, ideal |
| `cromemco.cb308r1` | CB-308: second ROM | optional | no | `CB-308: second ROM`, 1024, `84665dfc797c9f51bb659291b18399986ed846fb`, `03191ac1`, ideal |
| `cromemco.cb308r2` | CB-308: third ROM | optional | no | `CB-308: third ROM`, 1024, `efe36a712e2a038ee804e556c5ebe05443cf798e`, `695ea521`, ideal |
| `cromemco.cb308r3` | CB-308: fourth ROM | optional | no | `CB-308: fourth ROM`, 1024, `a7c14458f8636d860ae25b10387fa6f7f2ef6ef9`, `e3e4a778`, ideal |

## Gigatron (`gigatron`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gigatron.rom` | ROM | **required** | no | `ROM v5a`, 131072, `f82059ba0227ff48e4c687b90c8445da30213ee2`, `dcc071a6`, ideal |

## CC-40 (`cc40`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cc40.cpu` | The processor's own ROM | **required** | no | `C11002`, 2048, `3da8435ecbee143e7fa149ee8e1c92949bade1d8`, `a21bf6ab`, ideal |
| `cc40.system` | System ROM | **required** | no | `HN61256PC09`, 32768, `1b5c4052a53654363c458f75eac7a27f0752def6`, `f5322fab`, ideal |
| `cc40.lcd_font` | HD44780 character generator | **required** | no | `hd44780_a00.bin`, 4096, `65cf075a988cdcbb316b9afdd0529b374a1a65ec`, `e459877c`, ideal |

## TI-74 (`ti74`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ti74.cpu` | TI-74: the processor's own ROM | **required** | no | `C70009`, 4096, `530e3de42f2e304c8f4805ad389f38a459ec4e33`, `55a2f7c0`, ideal |
| `ti74.system` | TI-74: system ROM | **required** | no | `HN61256PC93`, 32768, `ba333959bd047ac18f461066816c4d56fe73de85`, `499b69d1`, ideal<br>`HN61256PD12`, 32768, `04a1e694a49d50602e45a7834846de4d9f7d587d`, `019aaa2f`, ideal |
| `ti74.cpu95` | TI-95: the processor's own ROM | optional | no | `C70011`, 4096, `3ff41946d014f72220a88803023b6a06d5086ce4`, `b4d0a5c1`, ideal |
| `ti74.system95` | TI-95: system ROM | optional | no | `HN61256PC95`, 32768, `c653f08590dbc28241a9f5a6c2541641bdb0208b`, `c46d29ae`, ideal |
| `ti74.lcd_font` | HD44780 character generator | **required** | no | `hd44780_a00.bin`, 4096, `65cf075a988cdcbb316b9afdd0529b374a1a65ec`, `e459877c`, ideal |

## PC-1500 (`pc1500`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pc1500.system` | PC-1500: system ROM | **required** | no | `sys1500.rom`, 16384, `4bf748ba4d7c2b7cd7da7f3fdefcdd2e4cd41c4e`, `d480b50d`, ideal |
| `pc1500.ce150` | CE-150 printer and cassette interface: its ROM | optional | no | `ce-150.rom`, 8192, `a3aa02a641a46c27c0d4c0dc025b0dbe9b5b79c8`, `8fa1df6d`, ideal |

## HP Series 80 (`hp85`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `hp85.sys1` | System ROM 1 | **required** | no | `HP-85A 0000`, 8192, `7836195389de2ac0eab7199835f5dc8f7dc41729`, `7724b1e9`, ideal |
| `hp85.sys2` | System ROM 2 | **required** | no | `HP-85A 2000`, 8192, `3cf1d08749103ee245d572550ba1b053ffc7ef57`, `50a85263`, ideal |
| `hp85.sys3` | System ROM 3 | **required** | no | `HP-85A 4000`, 8192, `4c5ce5afd28f6d776f16cabbbbcc09769ff306b7`, `0df385f0`, ideal |
| `hp85.rom000` | System ROM 0 | **required** | no | `HP-85A ROM 0`, 8192, `2374618d25d1a000ddb534ae4f55ebd98ce0fff3`, `e13b8ae3`, ideal |
| `hp85.chargen` | Characters | **required** | no | `HP-85 characters`, 1024, `32634fc73c1544aeeefda62ebb10349c5b40729f`, `9c402544`, ideal |
| `hp85.printer_chargen` | Printer's characters | **required** | no | `HP-85 printer's characters`, 1024, `fbf6bdd5d96df6aa5963f8cdfdeb180402b1cc85`, `abeaba27`, ideal |
| `hp85.hpib` | HP-IB interface's 8049 (82937A, HP-86B, HP-87XM) | optional | no | `1820-2437`, 2048, `44dfc8c3f431cd37a270b094f1db751214009214`, `687d1559`, ideal |
| `hp85b.sys` | System ROMs (HP-85B) | optional | no | `HP-85B 0000 to 5FFF`, 24576, `211403ddc0749d5f527483d867dd3151f0ff64f7`, `2ca77661`, ideal |
| `hp85b.rom000` | System ROM 0 (HP-85B) | optional | no | `HP-85B ROM 0`, 8192, `12ff0f7b5c29e24387ccd65ebcc4d22ef69a5b9e`, `b32998a8`, ideal |
| `hp85b.rom320` | Mass storage ROM (HP-85B) | optional | no | `HP-85B ROM 320`, 8192, `5df1c8db98a8dcfab7dbe25b598f6f6ae0b4e01e`, `efc8c67b`, ideal |
| `hp85b.rom321` | Electronic disk ROM (HP-85B) | optional | no | `HP-85B ROM 321`, 8192, `06aadb93846c08534aecdfc6889d896ad445ff56`, `24873ca5`, ideal |
| `hp86b.sys1` | System ROM 1 (HP-86B, HP-87XM) | optional | no | `HP-86B 0000`, 8192, `cc420742a5f03c466484a5063e0abcbc084bf298`, `bfa473b8`, ideal |
| `hp86b.sys2` | System ROM 2 (HP-86B, HP-87XM) | optional | no | `HP-86B 2000`, 8192, `760bef9c482f562677f80b18d6163a19ee7aea1c`, `2bc3ba4b`, ideal |
| `hp86b.sys3` | System ROM 3 (HP-86B, HP-87XM) | optional | no | `HP-86B 4000`, 8192, `209c91b9b972ab514c600752e2e4af68f984612e`, `86bf3b8b`, ideal |
| `hp86b.rom000` | System ROM 0 (HP-86B, HP-87XM) | optional | no | `HP-86B ROM 0`, 8192, `2b291607de101c7206bfae9520a18f1009929e9b`, `c3ca5c54`, ideal |
| `hp86b.rom001` | Graphics ROM (HP-86B, HP-87XM) | optional | no | `HP-86B ROM 1`, 8192, `e0fe840f9740bdb455fe1872869671f8712b7cff`, `59a1616c`, ideal |
| `hp86b.rom320` | Mass storage ROM (HP-86B, HP-87XM) | optional | no | `HP-86B ROM 320`, 8192, `e37ac61364830cfa214e6d1b9942cc1cde6ad01f`, `c921e2e4`, ideal |
| `hp86b.rom321` | Electronic disk ROM (HP-86B, HP-87XM) | optional | no | `HP-86B ROM 321`, 8192, `67711de228cc48a78d04b13f0a1c91dc26f7e87c`, `e6e5cc91`, ideal |
| `hp86b.chargen` | Characters (HP-86B, HP-87XM) | optional | no | `HP-86B characters`, 1280, `6b2ecef96906ead99cd688e54c507611747c8687`, `e90fad22`, ideal |

## NCR Decision Mate V (`dmv`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dmv.rom-c07` | Decision Mate V ROM for the colour board, C.07.00 | **required** | no | `dmv_mb_rom_33610.bin`, 8192, `0c7dd37704db4799e340cc836f887cd543e5c964`, `bf25f3f0`, ideal |
| `dmv.font` | Decision Mate V character ROM | **required** | no | `76161.bin`, 2048, `20ff4fc48e55eaf5131f6573fff93e7f97d2f45d`, `6e4df4f9`, ideal |
| `dmv.controller` | Decision Mate V keyboard controller (8741 on the main board) | **required** | no | `dmv_mb_8741_32678.bin`, 1024, `2c8251d6c8df9f507e11bf920869657f4d074db1`, `50d1dc4c`, ideal |
| `dmv.keyboard` | Decision Mate V keyboard (8741) | **required** | no | `dmv_kbmcu.bin`, 1024, `ed09048ef03c602dba17ad6fcfe125c082c9bb17`, `14e376de`, ideal |
| `dmv.rom-c06` | Decision Mate V ROM for the colour board, C.06.00 | optional | no | `dmv_mb_rom_32838.bin`, 8192, `e3a05e43aa1b09f0a857b8d54b00bcd321215bf6`, `d5ceb559`, ideal |
| `dmv.rom-m07` | Decision Mate V ROM for the monochrome board, M.07.00 | optional | no | `dmv_mb_rom_33609.bin`, 8192, `57bef9cc6379dea5730bc1477e8896508e00a349`, `120951b6`, ideal |
| `dmv.rom-m06` | Decision Mate V ROM for the monochrome board, M.06.00 | optional | no | `dmv_mb_rom_32676.bin`, 8192, `8d5dd9c1e66c96fcca271b6f673d6a0e784acb33`, `7796519e`, ideal |
| `dmv.k230` | K230 module's ROM for its 8088 | optional | no | `dmv_int_8088_32167.bin`, 4096, `4f50ef25008851ae6f0c670f19d63f4e61249581`, `f4a58880`, ideal |

## Tandy 2000 (`tandy2000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `tandy2000.u48` | Tandy 2000 ROM, even bytes (U48) | **required** | no | `484a00.u48`, 4096, `4b1f404a4337c67065dd272d62ff88dcdee5e34b`, `a5ee3e90`, ideal |
| `tandy2000.u47` | Tandy 2000 ROM, odd bytes (U47) | **required** | no | `474600.u47`, 4096, `a775cbfa110b7a88f32834aaa2a9b868cbeed25b`, `345701c5`, ideal |

## LC 80 (`lc80`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `lc80.bm075` | Monitor, 0000 | **required** | no | `BM075`, 1024, `044440b13e62addbc3f6a77369cfd16f99b39752`, `e754ef53`, ideal |
| `lc80.bm076` | Monitor, 0800 | **required** | no | `BM076`, 1024, `3a6cbd0c57c38eadb7055dca4b396c348567d1d5`, `2b544da1`, ideal |
| `lc80.2716` | Monitor in one ROM | optional | no | `2716`, 2048, `6fff953f0f1eee829fd774366313ab7e8053468c`, `b3025934`, ideal |
| `lc80.version2` | LC 80.2 monitor | optional | no | `LC 80.2`, 4096, `d9cddaf847831e4ab21854c0f895348b7fda20b8`, `2e06d768`, ideal |
| `lc80.chess_0000` | Chess board's monitor, 0000 | optional | no | `chess, 0000`, 4096, `f2be3f2a9d3780d59657e49b3abeffb0fc13db89`, `e3cca61d`, ideal |
| `lc80.chess_1000` | Chess board's monitor, 1000 | optional | no | `chess, 1000`, 4096, `0ea019b0944736ae5b842bf9aa3537300f259b98`, `b0323160`, ideal |
| `lc80.chess_c000` | Chess program, C000 | optional | no | `chess, C000`, 4096, `2f7b3fd046c965185606253f6cd9372da289ca6f`, `9c858d9c`, ideal |

## MPF-I (`mpf1`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mpf1.monitor` | MPF-I monitor | optional | no | `mpf1.u6`, 2048, `f618e2044b8f6e055e4d9a4c719b53bf16e22330`, `820030b1`, ideal |
| `mpf1.monitor_b` | MPF-IB monitor and BASIC | **required** | no | `mpf1b.u6`, 4096, `99cfbab739d71a914c39302d384d77bddc4b705b`, `28b06dac`, ideal |
| `mpf1.basic` | BASIC-MPF | optional | no | `basic-mpf.bin`, 2048, `36271201266ee7f6435c46cf41bc2ef9f77505b6`, `73ac279f`, ideal |
| `mpf1.printer` | PRT-MPF | optional | no | `prt-ib.u5`, 4096, `f31536ee9dbb9babb9ce16a7490db654ca0b5749`, `730f2fb0`, ideal |
| `mpf1.speech` | SSB-MPF | optional | no | `ssb-mpf.bin`, 4096, `35847f8164eed4c0794a8b74e5d7fa972b10eb90`, `f926334f`, ideal |
| `mpf1.sound` | SGB-MPF | optional | no | `sgb-mpf.bin`, 4096, `13f3c7243d691b66ad5f0dcbbc16488c8905a394`, `2d51d964`, ideal |

## MPF-IP (`mpf1p`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mpf1p.monitor` | Monitor 1.1 | **required** | no | `mpf-1p_v1.1.u2`, 8192, `a05cf397452fe6a03e1ea9320985654f5910b20f`, `8bb241d3`, ideal |
| `mpf1p.basic` | BASIC-MPF-IP | optional | no | `basic-ip.bin`, 8192, `62a15b020be2e95b7b465f96bd63dd6bb1655094`, `fe9c0f73`, ideal |
| `mpf1p.forth` | FORTH-MPF-IP | optional | no | `forth-ip.bin`, 8192, `4e62817885cb7262557c5da4765e75c371ee81b8`, `459a1715`, ideal |
| `mpf1p.printer` | PRT-MPF-IP | optional | no | `prt-ip_v1.1.u5`, 4096, `6a3e7daa7834d67fd572261ed4a9a62c4594fe3f`, `4dd2a4eb`, ideal |
| `mpf1p.speech` | SSB-MPF-IP | optional | no | `ssb-mpf_ip.bin`, 4096, `42a1ce714fe9017cc9c2838757bf072414c752d0`, `f28c9d0f`, ideal |

## Instructor 50 (`instructor50`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `instructor50.use` | USE monitor | **required** | no | `USE`, 2048, `4930b87d09046113ab172ba3fb31f5e455068ec7`, `131715a6`, ideal |

## Acorn Risc PC (`riscpc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `riscpc.350.0` | 0277,521-01.bin | **required** | no | `0277,521-01.bin`, 1048576, `d419cae91ad4e040861cf749f60d6f747eabe9ff`, `3bdf870e`, ideal<br>`0277,521-01.bin`, 1048576, `1b31d7a6e924bef0e0056c3a00a3fed95e55b175`, `8ba4444e`, ideal |
| `riscpc.350.1` | 0277,522-01.bin | **required** | no | `0277,522-01.bin`, 1048576, `0d204cbe433ab2a7a0962288f34c4f6829ad1dd5`, `1773be31`, ideal<br>`0277,522-01.bin`, 1048576, `f8c6e2a1deb4fda48aac2e9fa21b9e01955331cf`, `2bc95c9f`, ideal |
| `riscpc.360.0` | 1203,101-01.bin | optional | no | `1203,101-01.bin`, 2097152, `7217f942cdac55033b9a8eec4a89faa2dd63cd68`, `2eeded56`, ideal |
| `riscpc.360.1` | 1203,102-01.bin | optional | no | `1203,102-01.bin`, 2097152, `428403ed31682041f1e3d114ea02a688d24b7d94`, `6db87d21`, ideal |
| `riscpc.370.0` | 1203,191-01.bin | optional | no | `1203,191-01.bin`, 2097152, `9abc9ddb183a7747d5c6da528538626885987998`, ideal |
| `riscpc.370.1` | 1203,192-01.bin | optional | no | `1203,192-01.bin`, 2097152, `9a86597c54466eb3b76188274f577a5e6f56c155`, ideal |
| `riscpc.371.0` | 1203,261-01.bin | optional | no | `1203,261-01.bin`, 2097152, `ffccb52fa8e165d3f64545caae1c349c604386e9`, `8e3c570a`, ideal |
| `riscpc.371.1` | 1203,262-01.bin | optional | no | `1203,262-01.bin`, 2097152, `c340f29aeda3557ebd34419fcb28559fc9b620f8`, `cf4615b4`, ideal |
| `riscpc.402.0` | riscos402_1.bin | optional | no | `riscos402_1.bin`, 2097152, `d290e29a4de7be9eb36cbafbb2dc99b1c4ce7f72`, `4c32f7e2`, ideal |
| `riscpc.402.1` | riscos402_2.bin | optional | no | `riscos402_2.bin`, 2097152, `67f999c1ccf5419e0a142b7e07f809e13dfed425`, `7292b790`, ideal |
| `riscpc.439.0` | riscos439_1.bin | optional | no | `riscos439_1.bin`, 2097152, `a81fb7f1a8117f85e82764675445092d769aa9af`, `dab94cb8`, ideal |
| `riscpc.439.1` | riscos439_2.bin | optional | no | `riscos439_2.bin`, 2097152, `b73b73c87824045130840a19ce16fa12e388c039`, `22e6a5d4`, ideal |

## Acorn System (`acornsys`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `acornsys.dos` | Acorn DOS (Systems 3 and 4) | **required** | no | `Acorn DOS`, 4096, `4cb322dadcfba9c452797d6cc2096f0c92e8792c`, `9b1fbec4`, ideal |
| `acornsys.monitor` | System 1 monitor | optional | no | `System 1 monitor`, 512, `b987354c55beb5e2ced761970c3339b895a8c09d`, `43dcfc16`, ideal |
| `acornsys.cos` | Acorn COS (System 2) | optional | no | `Acorn COS`, 2048, `c587da5dcc6878dcd0bc823c508472d38296003e`, `38f59dc7`, ideal<br>`Acorn COS 4.0`, 2048, `c8c1fbfb8d2e8aa0fdf8e3dc80993ad404cc943d`, `af457ccc`, acceptable |
| `acornsys.dos5` | Acorn DOS (System 5) | optional | no | `System 5F, issue 1`, 8192, `e588298239b5360b5d1e15d5cd9f7fe2b1693e5d`, `cd80418d`, ideal |
| `acornsys.characters` | 80-column character generator (System 5) | optional | no | `80chvdu`, 2048, `04c326a745ba6a78185ebc2adeecb53a166a6ab3`, `a943f01b`, ideal |

## Sol-20 (`sol20`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sol20.solos` | Sol-20: SOLOS | **required** | no | `Sol-20: SOLOS`, 2048, `ac4510c3380ed4a31ccf4f538af3cb66b76701ef`, `4d0af383`, ideal |
| `sol20.consol` | Sol-20: CONSOL | optional | no | `Sol-20: CONSOL`, 1024, `84b81c60bb08a3a5435ec1be56a67aa695bce099`, `80bf6d85`, ideal |
| `sol20.dpmon` | Sol-20: DPMON | optional | no | `Sol-20: DPMON`, 2048, `60ff6e38082c50afcf0f40707ef65668a411008b`, `2a84f099`, ideal |
| `sol20.6574` | Sol-20: character generator MCM6574 | **required** | no | `Sol-20: character generator MCM6574`, 2048, `4d09aae2f933478532b7d3d1a2dee7123d9828ca`, `fd75df4f`, ideal |
| `sol20.6575` | Sol-20: character generator MCM6575 | optional | no | `Sol-20: character generator MCM6575`, 2048, `ab00798161d13f07bee3cf0e0070a2f0a805591f`, `cfdb76c2`, ideal |

## Heathkit H8, H88 and H89 (`heathkit`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `heathkit.h19_program` | Heathkit H19: terminal program | **required** | no | `Heath 444-46`, 4096, `fb4093d5b763be21a9580a0defebed664b1f7a7b`, `f4447da0`, ideal |
| `heathkit.h19_font` | Heathkit H19: characters | **required** | no | `Heath 444-29`, 2048, `130fb4ea8754106340c318592eec2d8a0deaf3d0`, `d595ac1d`, ideal |
| `heathkit.h19_keys` | Heathkit H19: keyboard | **required** | no | `Heath 444-37`, 2048, `df49ce64ae48652346a91648c58178a34fb37d3c`, `5c3e6972`, ideal |
| `heathkit.mtr89` | Heathkit H89: MTR-89 monitor | **required** | no | `Heath 444-62`, 2048, `ac6c6c1344ee4e09fb60d53c85c9b761217fe9dc`, `8f507972`, ideal |
| `heathkit.h17` | Heathkit H89: disk ROM | **required** | no | `Heath 444-19`, 2048, `0c0ee95d7cb1a760f924769e10c0db1678f2435c`, `26e80ae3`, ideal |
| `heathkit.mtr88` | Heathkit H88: MTR-88 monitor | optional | no | `Heath 444-40`, 2048, `bcc1569ad9da7babf0a4199cab96d8cd59b2dd78`, `093afb79`, ideal |
| `heathkit.xcon8` | Heathkit H8: XCON-8 monitor | optional | no | `Heath 444-70`, 4096, `965244277a3a8039a987e4c3593b52196e39b7e7`, `b04368f4`, ideal |
| `heathkit.pam8` | Heathkit H8: PAM-8 monitor | optional | no | `Heath 444-13`, 1024, `0e170077b6086be4e5cd10c17e012c0647688c39`, `e0745513`, ideal<br>`Heath 444-13, PAM-8GO`, 1024, `72421102b881706877f50537625fc2ab0b507752`, `9dbad129`, ideal |

## Altair 8800 and IMSAI 8080 (`altair`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `heathkit.h19_program` | Heathkit H19: terminal program | **required** | no | `Heath 444-46`, 4096, `fb4093d5b763be21a9580a0defebed664b1f7a7b`, `f4447da0`, ideal |
| `heathkit.h19_font` | Heathkit H19: characters | **required** | no | `Heath 444-29`, 2048, `130fb4ea8754106340c318592eec2d8a0deaf3d0`, `d595ac1d`, ideal |
| `heathkit.h19_keys` | Heathkit H19: keyboard | **required** | no | `Heath 444-37`, 2048, `df49ce64ae48652346a91648c58178a34fb37d3c`, `5c3e6972`, ideal |
| `altair.turnmon` | Altair 8800: turnkey monitor | **required** | no | `MITS Turnmon`, 256, `7007516178017ede524ea497f05f726249a666f5`, `3248a942`, ideal<br>`MITS Turnmon, another version`, 256, `125c76216954b681721fff84a3aca05094b21a28`, `5c629294`, ideal |
| `altair.dbl` | Altair 8800: disk boot loader | **required** | no | `MITS disk boot loader 4.1`, 256, `def83ce7bbf16960a87228d6ce94b192a2012c97`, `8e658905`, ideal<br>`MITS disk boot loader, an earlier one`, 256, `24f940ad70ad2829e1bc800c6790b6e993e6ebf6`, `7c5232f3`, ideal |
| `altair.imsai_monitor` | IMSAI 8080: monitor 1.0 | optional | no | `IMSAI monitor 1.0`, 1920, `cee70984aefec98974629d20d06808a654bd41c2`, `e46f950d`, ideal |

## HomeLab and BraiLab (`homelab`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `homelab.hl2_1` | HomeLab 2 ROM, 0000 | optional | no | `HomeLab 2 ROM, 0000`, 2048, `da93b65befd83513dc762663b234227ba804124d`, `205365f7`, ideal |
| `homelab.hl2_2` | HomeLab 2 ROM, 0800 | optional | no | `HomeLab 2 ROM, 0800`, 2048, `b53bc6ae2b75975618fc90e7181fa5d21409fce1`, `696af3c1`, ideal |
| `homelab.hl2_3` | HomeLab 2 ROM, 1000 | optional | no | `HomeLab 2 ROM, 1000`, 2048, `e98510abb715dbf513e1b29fb6b09ab54e9483b7`, `69e57e8c`, ideal |
| `homelab.hl2_4` | HomeLab 2 ROM, 1800 | optional | no | `HomeLab 2 ROM, 1800`, 2048, `34f0bad41302b059322018abc3d1c2336ecfbea8`, `97cbbe74`, ideal |
| `homelab.hl2_m` | HomeLab 2 monitor, 2000 | optional | no | `HomeLab 2 monitor, 2000`, 2048, `e121dfb97cc8ea99193a9396a9f7af08585e0ff0`, `10040235`, ideal |
| `homelab.hl3_1` | HomeLab 3 ROM, 0000 | optional | no | `HomeLab 3 ROM, 0000`, 4096, `8ac40ca889b8c26cdf74ca309fbafd70dcfdfbec`, `6b90a8ea`, ideal |
| `homelab.hl3_2` | HomeLab 3 ROM, 1000 | optional | no | `HomeLab 3 ROM, 1000`, 4096, `aff371d17f61cb60c464998e092f04d5d85c4d52`, `bcac3c24`, ideal |
| `homelab.hl3_3` | HomeLab 3 ROM, 2000 | optional | no | `HomeLab 3 ROM, 2000`, 4096, `ad74c7793f5dc22061a88ef31d3407267ad08719`, `ab1b4ab0`, ideal |
| `homelab.hl3_4` | HomeLab 3 ROM, 3000 | optional | no | `HomeLab 3 ROM, 3000`, 4096, `2ef5d46f359616e7d0e5a124df528de44f0e850b`, `bf67eff9`, ideal |
| `homelab.hl4_1` | HomeLab 4 ROM, 0000 | **required** | no | `HomeLab 4 ROM, 0000`, 4096, `90fc5595da8431616aee56eb5143b9f04281e798`, `a549b2d4`, ideal |
| `homelab.hl4_2` | HomeLab 4 ROM, 1000 | **required** | no | `HomeLab 4 ROM, 1000`, 4096, `d32004bc1553f802b9d3266709552f7d5315fe44`, `151d33e8`, ideal |
| `homelab.hl4_3` | HomeLab 4 ROM, 2000 | **required** | no | `HomeLab 4 ROM, 2000`, 4096, `8470cff2e3442101e6a0bc655358b3a6fc1ef944`, `39571ab1`, ideal |
| `homelab.hl4_4` | HomeLab 4 ROM, 3000 | **required** | no | `HomeLab 4 ROM, 3000`, 4096, `ffbdb3c1819c7357e2a0fc6317c111a8a7ecfcd5`, `f4b77ca2`, ideal |
| `homelab.brl1` | BraiLab 4 ROM, 0000 | optional | no | `BraiLab 4 ROM, 0000`, 4096, `3a2e853e0a39e05a04a8db58e1a76de1eda579c9`, `02323403`, ideal |
| `homelab.brl2` | BraiLab 4 ROM, 1000 | optional | no | `BraiLab 4 ROM, 1000`, 4096, `1c01398e16a1cbe4103e1be769347ceae873e090`, `36173fbc`, ideal |
| `homelab.brl3` | BraiLab 4 ROM, 2000 | optional | no | `BraiLab 4 ROM, 2000`, 4096, `1a24e6c5f9c370ff6cb25045cb9d95e664467eb5`, `d3cdd108`, ideal |
| `homelab.brl4` | BraiLab 4 ROM, 3000 | optional | no | `BraiLab 4 ROM, 3000`, 4096, `00fe40c4c2c64a49bb429fb2b27cc7e0d0025a85`, `d4047885`, ideal |
| `homelab.brl5` | BraiLab 4 ROM, D000 | optional | no | `BraiLab 4 ROM, D000`, 4096, `4b683b9be23b47117901fe874072eb7aa481e4ff`, `8a76be04`, ideal |
| `homelab.characters2` | HomeLab 2 characters | optional | no | `HomeLab 2`, 2048, `639dd82ed29985dc69830aca3b904b6acc8fe54a`, `2e669d40`, ideal |
| `homelab.characters3` | HomeLab 3 characters | **required** | no | `HomeLab 3 and later`, 2048, `49399c42d60a11b218a225856da86a9f3975a78a`, `f58ee39b`, ideal |
| `homelab.characters_1` | HomeLab character ROM 1 | optional | no | `HomeLab character ROM 1`, 2048, `bf4b1ab49dd3fcdedadb58abad59f48e3b895121`, `5da61a0a`, ideal |
| `homelab.characters_2` | HomeLab character ROM 2 | optional | no | `HomeLab character ROM 2`, 2048, `4d1596019013d88b1732ed961cda431fe69e811e`, `eab28b4d`, ideal |
| `homelab.characters_3` | HomeLab character ROM 3 | optional | no | `HomeLab character ROM 3`, 2048, `9886e7e6f38f52e4af15f64697c65bef37f54d16`, `60ed093b`, ideal |
| `homelab.characters_4` | HomeLab character ROM 4 | optional | no | `HomeLab character ROM 4`, 2048, `bf83350c192351589bb6b3b08db626a030aeebc8`, `66f14696`, ideal |

## Multitech MPF-II (`mpf2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mpf2.rom` | MPF-II BASIC and monitor | **required** | no | `MPF-II BASIC and monitor`, 16384, `92378b0db561632b58a9b36a85f8fb00796198bb`, `8780189f`, ideal |
| `mpf2.tk2000` | TK2000 BASIC and monitor | optional | no | `TK2000 BASIC and monitor`, 16384, `bb37844c31616046630868a4399ee3d55d6df277`, `dfdbacc3`, ideal |
| `mpf2.disk2` | Disk card's start-up program (Apple 341-0027) | optional | no | `Disk card's start-up program (Apple 341-0027)`, 256, `d4181c9f046aafc3fb326b381baac809d9e38d16`, `ce7144f6`, ideal |
| `mpf2.disk2_sequencer` | Disk card's sequencer (Apple 341-0028) | optional | no | `Disk card's sequencer (Apple 341-0028)`, 256, `e5c38009b679757b410809bc09a85008ab83212b`, `661a54d0`, ideal |

## PEL Orao (`orao`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `orao.basic102` | Orao 102 BASIC | optional | no | `Orao 102 BASIC`, 8192, `b9d4a544fae13a9c492af027545178addd557111`, `42ae6f69`, ideal |
| `orao.monitor102` | Orao 102 monitor | optional | no | `Orao 102 monitor`, 8192, `3959d717f96558823ccc806c842d2fb5ab0c3890`, `94ebdc94`, ideal |
| `orao.basic103` | Orao 103 BASIC | **required** | no | `Orao 103 BASIC`, 8192, `499c5a4bd930c26ec6226623c2793b4c7f771658`, `35daf5da`, ideal |
| `orao.monitor103` | Orao 103 monitor | **required** | no | `Orao 103 monitor`, 8192, `0e213287b0b520440af6a2a6297788a9356818c2`, `e7076014`, ideal |

## Myarc Geneve 9640 (`geneve`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `geneve.boot098` | Geneve boot ROM 0.98 (1987) | optional | no | `Geneve boot ROM 0.98 (1987)`, 16384, `2d5d09177afe97d63ceb3ad59b498b1c9e2153f7`, `b2e20df9`, ideal |
| `geneve.boot100` | Geneve boot ROM 1.00 (1990) | **required** | no | `Geneve boot ROM 1.00 (1990)`, 16384, `b44618b54dabac3882543e18555d482b299e0109`, `8001e386`, ideal |
| `geneve.boot200` | Geneve boot ROM 2.00 (2021) | optional | no | `Geneve boot ROM 2.00 (2021)`, 16384, `15d3bb48edb301364ecbd42025c4a2539cc3070d`, `cc159fd6`, ideal |
| `geneve.genmod100` | GenMod boot ROM 1.00 (1990) | optional | no | `GenMod boot ROM 1.00 (1990)`, 16384, `6ef297eda78dc705946f6494e9d7e95e5216ec47`, `19b89479`, ideal |
| `geneve.genmod200` | GenMod boot ROM 2.00 (2021) | optional | no | `GenMod boot ROM 2.00 (2021)`, 16384, `139ed03d365b21123295cd99c73736ee424dbb74`, `0a66c714`, ideal |
| `geneve.myarc` | Myarc DDCC-1 disk controller's ROM | **required** | no | `Myarc DDCC-1 disk controller's ROM`, 8192, `17af3130d3631b1bc1aa4d7e32a1b1feb66bbfb6`, `042968a9`, ideal |
| `geneve.corcomp1` | CorComp disk controller's first ROM | optional | no | `CorComp disk controller's first ROM`, 8192, `bd30103d80c43d4b35e0669145cef7b5c6b9813b`, `f010e273`, ideal |
| `geneve.corcomp2` | CorComp disk controller's second ROM | optional | no | `CorComp disk controller's second ROM`, 8192, `7744f777b51eedf614f766576bbc3f8c2c2e0042`, `0cad8f5b`, ideal |
| `geneve.disk1` | TI disk controller's first ROM | optional | no | `TI disk controller's first ROM`, 4096, `0c24fb4944843ad3f08b0b139244a6bb05e1c6c2`, `693c6b6e`, ideal |
| `geneve.disk2` | TI disk controller's second ROM | optional | no | `TI disk controller's second ROM`, 4096, `3646c3bcd2dce16b918ee01ea65312f36ae811d2`, `2c921087`, ideal |
| `geneve.speech1` | Speech Synthesizer's first ROM | optional | no | `Speech Synthesizer's first ROM`, 16384, `0ef4f178716b575a1c0c970c56af8a8d97561ffe`, `1f58b571`, ideal |
| `geneve.speech2` | Speech Synthesizer's second ROM | optional | no | `Speech Synthesizer's second ROM`, 16384, `a367242c2c96cebf0e2bf21862f3f6734b2b3020`, `65d00401`, ideal |

## Texas Instruments TI-99/8 (`ti998`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ti998.rom0` | TI-99/8 ROM 0 | **required** | no | `TI-99/8 ROM 0`, 8192, `13190c5e834baa9c0a70066b566cfcef438ed88a`, `901eb8d6`, ideal |
| `ti998.rom1` | TI-99/8 ROM 1 | **required** | no | `TI-99/8 ROM 1`, 32768, `42c6aed44802cfabdd26b565d6e5ddfcd689f11e`, `b574461a`, ideal |
| `ti998.pascal` | TI-99/8 Pascal ROM | **required** | no | `TI-99/8 Pascal ROM`, 16384, `32212ce6426ceccbff73d342d4a3ef699c0ae1e4`, `d7ed6dd6`, ideal |
| `ti998.sys0` | TI-99/8 system GROM 0 | **required** | no | `TI-99/8 system GROM 0`, 6144, `7327095bf4f390476e69d9fd8424e98ea1f2325a`, `1026db60`, ideal |
| `ti998.sys1` | TI-99/8 system GROM 1 | **required** | no | `TI-99/8 system GROM 1`, 6144, `19be8a07d674bc7554c2bc9c7a5725d81e888e6e`, `93a43d65`, ideal |
| `ti998.sys2` | TI-99/8 system GROM 2 | **required** | no | `TI-99/8 system GROM 2`, 6144, `f65e0fcb2c63e230b4a9563c72f91259b94ce955`, `06f2b901`, ideal |
| `ti998.tts0` | TI-99/8 text-to-speech GROM 0 | **required** | no | `TI-99/8 text-to-speech GROM 0`, 6144, `4b5ef7f1aa43a87e7ae4f02090944be5c39b1f26`, `44501071`, ideal |
| `ti998.tts1` | TI-99/8 text-to-speech GROM 1 | **required** | no | `TI-99/8 text-to-speech GROM 1`, 6144, `bb95befa2ffba2cc17ac437386e069e8ff621248`, `5a271d9e`, ideal |
| `ti998.tts2` | TI-99/8 text-to-speech GROM 2 | **required** | no | `TI-99/8 text-to-speech GROM 2`, 6144, `17063e33ee8709d0df8030f38bb92c4322d55e1e`, `d52502df`, ideal |
| `ti998.tts3` | TI-99/8 text-to-speech GROM 3 | **required** | no | `TI-99/8 text-to-speech GROM 3`, 6144, `119b6df9211b5399245e017721fc51b88b60879f`, `86c12396`, ideal |
| `ti998.tts4` | TI-99/8 text-to-speech GROM 4 | **required** | no | `TI-99/8 text-to-speech GROM 4`, 6144, `dcb044f71d7f8a165b41f39e35a368d8f2d63b67`, `f17a2ef8`, ideal |
| `ti998.tts5` | TI-99/8 text-to-speech GROM 5 | **required** | no | `TI-99/8 text-to-speech GROM 5`, 6144, `dff714da68de352db93fba309db8e5a8ae7cab1a`, `7dc41301`, ideal |
| `ti998.tts6` | TI-99/8 text-to-speech GROM 6 | **required** | no | `TI-99/8 text-to-speech GROM 6`, 6144, `e927d8b3f8b32aa4fb9f7d080d5262c566a77fc7`, `7e310a90`, ideal |
| `ti998.tts7` | TI-99/8 text-to-speech GROM 7 | **required** | no | `TI-99/8 text-to-speech GROM 7`, 6144, `1e6f9f8ec7df4b997a7579be742d0a7d54bc8763`, `3a9d20df`, ideal |
| `ti998.pas1_0` | TI-99/8 first Pascal GROM 0 | **required** | no | `TI-99/8 first Pascal GROM 0`, 6144, `cf15912d6dae5a450e0cfd796aa36ea5e521dc56`, `2d948672`, ideal |
| `ti998.pas1_1` | TI-99/8 first Pascal GROM 1 | **required** | no | `TI-99/8 first Pascal GROM 1`, 6144, `d5884bb2af21c8027311478ee506beac6f46203d`, `7d64a842`, ideal |
| `ti998.pas1_2` | TI-99/8 first Pascal GROM 2 | **required** | no | `TI-99/8 first Pascal GROM 2`, 6144, `03826882ce10fb5a6b3a9ccc85d3d1fe51979d0b`, `e5ed8900`, ideal |
| `ti998.pas1_3` | TI-99/8 first Pascal GROM 3 | **required** | no | `TI-99/8 first Pascal GROM 3`, 6144, `fdbe163773b8a30fa6b9508e679be6fa4f99bf7a`, `87aaf19e`, ideal |
| `ti998.pas1_4` | TI-99/8 first Pascal GROM 4 | **required** | no | `TI-99/8 first Pascal GROM 4`, 6144, `5ab06aa75ca694b1035ce5ac0bebacc928721388`, `d3e789a5`, ideal |
| `ti998.pas1_5` | TI-99/8 first Pascal GROM 5 | **required** | no | `TI-99/8 first Pascal GROM 5`, 6144, `44b2cef29c2d5304a0dcfedbdcdf9f21f2201bf9`, `49fd90bd`, ideal |
| `ti998.pas1_6` | TI-99/8 first Pascal GROM 6 | **required** | no | `TI-99/8 first Pascal GROM 6`, 6144, `e29049f0597d5de0bfd5c9c7bfea902abe858010`, `31bac4ab`, ideal |
| `ti998.pas1_7` | TI-99/8 first Pascal GROM 7 | **required** | no | `TI-99/8 first Pascal GROM 7`, 6144, `75e87123efde885e27dd749e07cb189eb2cc45a8`, `71534098`, ideal |
| `ti998.pas2_0` | TI-99/8 second Pascal GROM 0 | **required** | no | `TI-99/8 second Pascal GROM 0`, 6144, `b89957fbff094b758746391a69dea6907c66b950`, `0ceef210`, ideal |
| `ti998.pas2_1` | TI-99/8 second Pascal GROM 1 | **required** | no | `TI-99/8 second Pascal GROM 1`, 6144, `4695b7f979f59a01ec16c55e4587c3379482b658`, `fc87de25`, ideal |
| `ti998.pas2_2` | TI-99/8 second Pascal GROM 2 | **required** | no | `TI-99/8 second Pascal GROM 2`, 6144, `6ffe501981a1112be1af596a489d96e287fc6be5`, `e833e350`, ideal |
| `ti998.speech1` | Speech chip's first ROM | optional | no | `Speech chip's first ROM`, 16384, `0ef4f178716b575a1c0c970c56af8a8d97561ffe`, `1f58b571`, ideal |
| `ti998.speech2` | Speech chip's second ROM | optional | no | `Speech chip's second ROM`, 16384, `a367242c2c96cebf0e2bf21862f3f6734b2b3020`, `65d00401`, ideal |
| `ti998.hx5102_1` | HX5102 disk drive ROM 1 | optional | no | `HX5102 disk drive ROM 1`, 8192, `1532f6f23e0104326c21909cb0ec46936242a12a`, `40621a77`, ideal |
| `ti998.hx5102_2` | HX5102 disk drive ROM 2 | optional | no | `HX5102 disk drive ROM 2`, 8192, `2f1d01378943436f0abd5b20710f6c8c175fde13`, `57c2603b`, ideal |

## Texas Instruments TI-99/2 (`ti992`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ti992.32k_0` | TI-99/2 32K ROM 0 | **required** | no | `TI-99/2 32K ROM 0`, 8192, `ef2e0c5f0492d7d024ebfe3fad29c2b57ea849e1`, `01b94f06`, ideal |
| `ti992.32k_1` | TI-99/2 32K ROM 1 | **required** | no | `TI-99/2 32K ROM 1`, 8192, `32ed98481998be295e637eaa2117337cfa4a7984`, `0a32f80a`, ideal |
| `ti992.32k_2` | TI-99/2 32K ROM 2 | **required** | no | `TI-99/2 32K ROM 2`, 8192, `d43e0952538e66e2cedc307b71b65cb388cbe8e3`, `10c11fab`, ideal |
| `ti992.32k_3` | TI-99/2 32K ROM 3 | **required** | no | `TI-99/2 32K ROM 3`, 8192, `e01892b1b110d7d592a7e7f1f39f9f46ea0818db`, `34dd52ed`, ideal |
| `ti992.24k_0` | TI-99/2 24K ROM 0 | optional | no | `TI-99/2 24K ROM 0`, 8192, `71d9048fed0317cfcc4cd966dcbc3bc163080cf9`, `c57436f1`, ideal |
| `ti992.24k_1` | TI-99/2 24K ROM 1 | optional | no | `TI-99/2 24K ROM 1`, 8192, `931931d61732bacdab1da227c01b8045ca860f0b`, `be22c6c4`, ideal |
| `ti992.24k_2` | TI-99/2 24K ROM 2 | optional | no | `TI-99/2 24K ROM 2`, 8192, `91624a16aa2c62c7ebc23128308709efdebddca3`, `926ca20e`, ideal |
| `ti992.hx5102_1` | HX5102 disk drive ROM 1 | optional | no | `HX5102 disk drive ROM 1`, 8192, `1532f6f23e0104326c21909cb0ec46936242a12a`, `40621a77`, ideal |
| `ti992.hx5102_2` | HX5102 disk drive ROM 2 | optional | no | `HX5102 disk drive ROM 2`, 8192, `2f1d01378943436f0abd5b20710f6c8c175fde13`, `57c2603b`, ideal |

## Luxor ABC 80 (`abc80`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `abc80.basic0_9913` | ABC 80 BASIC 9913, &0000 | **required** | no | `ABC 80 BASIC 9913, &0000`, 4096, `9883396edd334835a844dcaa792d29599a8c67b9`, `e2afbf48`, ideal |
| `abc80.basic1_9913` | ABC 80 BASIC 9913, &1000 | **required** | no | `ABC 80 BASIC 9913, &1000`, 4096, `30968054bba7c2aecb4d54864b75a446c1b8fdb1`, `d224412a`, ideal |
| `abc80.basic2_9913` | ABC 80 BASIC 9913, &2000 | **required** | no | `ABC 80 BASIC 9913, &2000`, 4096, `5df45909c2c4296e5701c6c99dfaa9b10b3a729b`, `1502ba5b`, ideal |
| `abc80.basic3_9913` | ABC 80 BASIC 9913, &3000 | **required** | no | `ABC 80 BASIC 9913, &3000`, 4096, `28b6cf7f5a4f81e017c2af091c3719657f981710`, `bc8860b7`, ideal |
| `abc80.basic3_10042` | ABC 80 BASIC 10042, &3000 | optional | no | `ABC 80 BASIC 10042, &3000`, 4096, `4262137cff9dfc82c5bd5727994ed5f9b7d22395`, `346f0cdb`, ideal |
| `abc80.basic0_11273` | ABC 80 BASIC 11273, &0000 | optional | no | `ABC 80 BASIC 11273, &0000`, 4096, `9aee1d085122f4537c3e6ecdab9d799bd429ef52`, `7c004fb6`, ideal |
| `abc80.basic1_11273` | ABC 80 BASIC 11273, &1000 | optional | no | `ABC 80 BASIC 11273, &1000`, 4096, `f7719f3af9173601a2aa23ae38ae00de1a387ad8`, `d1850a84`, ideal |
| `abc80.basic2_11273` | ABC 80 BASIC 11273, &2000 | optional | no | `ABC 80 BASIC 11273, &2000`, 4096, `3e5017e8cacad1f13215242f1bbd89d1d3eee131`, `b55528e9`, ideal |
| `abc80.basic3_11273` | ABC 80 BASIC 11273, &3000 | optional | no | `ABC 80 BASIC 11273, &3000`, 4096, `181db748cef22cdcccd311a60aa6189c85343db7`, `659cab1e`, ideal |
| `abc80.hsync` | ABC 80 horizontal PROM (K5) | **required** | no | `ABC 80 horizontal PROM (K5)`, 256, `63e718a39537f37286ea183e6469808c271dbfa5`, `e4f7e018`, ideal |
| `abc80.vsync` | ABC 80 vertical PROM (K2) | **required** | no | `ABC 80 vertical PROM (K2)`, 512, `bcc1c4fafe68b3500b03de785ca32abd63cea252`, `445a45b9`, ideal |
| `abc80.attribute` | ABC 80 attribute PROM (J3) | **required** | no | `ABC 80 attribute PROM (J3)`, 256, `2d3bdf2d3a2a88ddb1c0c637967e1b2b9541a928`, `6c46811c`, ideal |
| `abc80.line` | ABC 80 line PROM (K1) | **required** | no | `ABC 80 line PROM (K1)`, 512, `96f37b0ca65aa8af4242bad38124f410b7f657fe`, `74de7a0b`, ideal |
| `abc80.characters` | ABC 80 character generator (SN74S263) | **required** | no | `ABC 80 character generator (SN74S263)`, 2560, `354783c8f2865f73dc55918c9810c66f3aca751f`, `9e064e91`, ideal |
| `abc80.ufd20` | ABC 80 UFD-DOS 20 | optional | no | `ABC 80 UFD-DOS 20`, 4096, `403997a06cf6495b8fa13dc74eff6a64ef7aa53e`, `69b09c0b`, ideal |
| `abc80.dosdd80` | ABC 80 ABC-DOS DD | optional | no | `ABC 80 ABC-DOS DD`, 4096, `ae462633f3a9c142bb029beb14749a84681377fa`, `36db4c15`, ideal |
| `abc80.abcdos` | ABC 80 ABC-DOS | optional | no | `ABC 80 ABC-DOS`, 4096, `a6b3a9587714f8db807c05bee6c71c0684363744`, `2cb2192f`, ideal |
| `abc80.tkn80` | TKN80 card ROM | optional | no | `TKN80 card ROM`, 4096, `b0263c65db39667a6fe62e61f73fe591ea10f14b`, `f0d2e4fa`, ideal |
| `abc80.abc80l` | ABC 80 L extended BASIC | optional | no | `ABC 80 L extended BASIC 3.0`, 2048, `07ffbc1e9374e232f0dd9ff7ca49dd87aef6e915`, `e25f14e4`, ideal |
| `abc80.fdc` | ABC 830/832/838 disk controller ROM (55 21046) | optional | no | `ABC 830/832/838 disk controller ROM (55 21046)`, 8192, `61ad271de53152c1640c0b364fce46d1b0b4c7e2`, `86622f52`, ideal |

## Luxor ABC 800, 802 and 806, Facit DTC (`abc800`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `abc800.c0` | ABC 800 C BASIC, &0000 | optional | no | `ABC 800 C BASIC, &0000`, 4096, `a1acd817ff8c2ed93935a163c5cf3d83d8bd6fb5`, `37009d29`, ideal |
| `abc800.c1` | ABC 800 C BASIC, &1000 | optional | no | `ABC 800 C BASIC, &1000`, 4096, `bb4523ab1d190bc787f1923567b86795f66c26e2`, `ff15a28d`, ideal |
| `abc800.c2` | ABC 800 C BASIC, &2000 | optional | no | `ABC 800 C BASIC, &2000`, 4096, `32d1639769c4a20b7a45c44f4c6993f77397f7a1`, `6ff2f528`, ideal |
| `abc800.c3` | ABC 800 C BASIC, &3000 | optional | no | `ABC 800 C BASIC, &3000`, 4096, `964eb28e3d9779d1b13e0e938495133bbdb3aed3`, `9a43c47a`, ideal |
| `abc800.c4` | ABC 800 C BASIC, &4000 | optional | no | `ABC 800 C BASIC, &4000`, 4096, `0c4543766fe9b10bee333f3f832f6f2209e449f8`, `ba18db9c`, ideal |
| `abc800.c5` | ABC 800 C BASIC, &5000 | optional | no | `ABC 800 C BASIC, &5000`, 4096, `44ebe417e3fa8d7878c23b56782aac8b443f1bfc`, `abbeb026`, ideal |
| `abc800.m0` | ABC 800 M BASIC, &0000 | optional | no | `ABC 800 M BASIC, &0000`, 4096, `7d0f5639a528d8d8130a22fe688d3218c77839dc`, `f85b274c`, ideal |
| `abc800.m1` | ABC 800 M BASIC, &1000 | optional | no | `ABC 800 M BASIC, &1000`, 4096, `ec6210686dd9d03a5ed8c4a4e30e25834aeef71d`, `1e99fbdc`, ideal |
| `abc800.m2` | ABC 800 M BASIC, &2000 | optional | no | `ABC 800 M BASIC, &2000`, 4096, `64fcc0f03fbc78e4c8056e1fa22aee12b3084ef5`, `ac196ba2`, ideal |
| `abc800.m3` | ABC 800 M BASIC, &3000 | optional | no | `ABC 800 M BASIC, &3000`, 4096, `5a51ac4a34443e14112a6bae16c92b5eb636603f`, `3ea2b5ee`, ideal |
| `abc800.facit3` | Facit DTC BASIC, &3000 | optional | no | `Facit DTC BASIC, &3000`, 4096, `f7c33906cd3a9b6ebfb4faa6c49e9813d610b0a1`, `f5e4a43c`, ideal |
| `abc800.m4` | ABC 800 M BASIC, &4000 | optional | no | `ABC 800 M BASIC, &4000`, 4096, `9603ce2a7b2d7b1cbeb525f5493de7e5c1e5a803`, `695cb626`, ideal |
| `abc800.m5` | ABC 800 M BASIC, &5000 | optional | no | `ABC 800 M BASIC, &5000`, 4096, `95338efa3b64b2a602a03bffc79f9df297e9534a`, `b4b02358`, ideal |
| `abc800.dos` | ABC 800 UFD-DOS 20, &6000 | optional | no | `ABC 800 UFD-DOS 20, &6000`, 4096, `4bd2a541314e53955a0d53ef2f9822a202daa485`, `c311b57a`, ideal |
| `abc800.options` | ABC 800 options, &7000 | optional | no | `ABC 800 options, &7000`, 4096, `5171e43213a402c2d96dee33453c8306ac1aafc8`, `774511ab`, ideal |
| `abc800.802_0` | ABC 802 BASIC, &0000 | optional | no | `ABC 802 BASIC, &0000`, 8192, `4b7731ef801f9a03de0b5acd955f1e4a1828355d`, `b86537b2`, ideal |
| `abc800.802_1` | ABC 802 BASIC, &2000 | optional | no | `ABC 802 BASIC, &2000`, 8192, `f12a7c0fe5670ffed53c794d96eb8959c4d9f828`, `3561c671`, ideal |
| `abc800.802_2` | ABC 802 BASIC, &4000 | optional | no | `ABC 802 BASIC, &4000`, 8192, `535cfd66c84c0370fd022d6edf702d3d1ad1b113`, `8dcb1cc7`, ideal |
| `abc800.802_3` | ABC 802 DOS and options, &6000 | optional | no | `ABC 802 DOS and options, &6000`, 8192, `a1d4cb45cf5ae21e636dddfa70c99bfd2050ad60`, `fc8be7a8`, ideal |
| `abc800.806_0` | ABC 806 BASIC, &0000 | optional | no | `ABC 806 BASIC, &0000`, 4096, `9b45592273a5673e4952c6fe7965fc9398c49827`, `27083191`, ideal |
| `abc800.806_1` | ABC 806 BASIC, &1000 | optional | no | `ABC 806 BASIC, &1000`, 4096, `f0b82089c5c8191fbc6a3ee2c78ce730c7dd5145`, `eb0a08fd`, ideal |
| `abc800.806_2` | ABC 806 BASIC, &2000 | optional | no | `ABC 806 BASIC, &2000`, 4096, `013bc0a2661f4630c39b340965872bf607c7bd45`, `97a95c59`, ideal |
| `abc800.806_3` | ABC 806 BASIC, &3000 | optional | no | `ABC 806 BASIC, &3000`, 4096, `991a59ed7796bdcfed310012b2bec50f0b8df01c`, `b50e418e`, ideal |
| `abc800.806_4` | ABC 806 BASIC, &4000 | optional | no | `ABC 806 BASIC, &4000`, 4096, `49a7c33623642b49dea3d7397af5a8b9dde8185b`, `17a87c7d`, ideal |
| `abc800.806_5` | ABC 806 BASIC, &5000 | optional | no | `ABC 806 BASIC, &5000`, 4096, `95338efa3b64b2a602a03bffc79f9df297e9534a`, `b4b02358`, ideal |
| `abc800.806_6` | ABC 806 DOS, &6000 | optional | no | `ABC 806 DOS, &6000`, 4096, `0dad83088222cb076648e23f50fec2fddc968883`, `a2e38260`, ideal |
| `abc800.806_7` | ABC 806 options, &7000 | optional | no | `ABC 806 options, &7000`, 4096, `02d4e38009c71b84952eb3b8432ad32a98a7fe16`, `3eb5f6a1`, ideal |
| `abc800.saa5052` | ABC 800 C character generator (SAA5052) | optional | no | `ABC 800 C character generator (SAA5052)`, 960, `ec4bc515e28e851a6433f7ca0a11ede0f1d21a68`, `2eb76737`, ideal |
| `abc800.chars_m` | ABC 800 M character generator | optional | no | `ABC 800 M character generator`, 2048, `997313781ddcbbb7121dbf9eb5f2c6b4551fc799`, `f9152163`, ideal |
| `abc800.chars_802` | ABC 802 character generator | optional | no | `ABC 802 character generator`, 4096, `04cb5fc5f3d7ba9b9a5ae0ec94241d1fe83647f7`, `4d54eed8`, ideal |
| `abc800.chars_806` | ABC 806 character generator | optional | no | `ABC 806 character generator`, 4096, `e466e80ec989fbd522c89a67d274b8f0bed1ff72`, `b17c51c5`, ideal |
| `abc800.hru2` | ABC 800 high resolution colour PROM (HRU II) | optional | no | `ABC 800 high resolution colour PROM (HRU II)`, 512, `4ad16dc0992e31cdb2e644c7be81d334a56f7ad6`, `8e9d7cdc`, ideal |
| `abc800.rad` | ABC 806 character row PROM (60 90241-01) | optional | no | `ABC 806 character row PROM (60 90241-01)`, 512, `4fe228ce3b84ed6f0ffd5431f2f33b94c3e5268b`, `ad549ebb`, ideal |
| `abc800.v50` | ABC 806 line PROM (60 90242-01) | optional | no | `ABC 806 line PROM (60 90242-01)`, 512, `d81e55cdddc36f5d41bf0a33104c75fac590b764`, `788a56d8`, ideal |
| `abc800.kb800` | ABC 800 keyboard (8048) | optional | no | `ABC 800 keyboard (8048)`, 1024, `1824c5d304bbd09f97056cfa408e1b18b5219ba2`, `05c4dce5`, ideal |
| `abc800.kb77` | ABC 77 keyboard, for the ABC 802 and 806 | optional | no | `ABC 77 keyboard, for the ABC 802 and 806`, 2048, `04a30141ac611d0544bbb786061515040c23480c`, `635986ce`, ideal |
| `abc800.fdc` | ABC 830/832/838 disk controller ROM (55 21046) | optional | no | `ABC 830/832/838 disk controller ROM (55 21046)`, 8192, `61ad271de53152c1640c0b364fce46d1b0b4c7e2`, `86622f52`, ideal |

## Bally Professional Arcade / Astrocade (`astrocade`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `astrocade.arcade` | Bally Professional Arcade ROM | **required** | no | `Bally Professional Arcade ROM`, 8192, `b902c941997c9d150a560435bf517c6a28137ecc`, `ebc77f3a`, ideal |
| `astrocade.home_library` | Bally Home Library Computer ROM | optional | no | `Bally Home Library Computer ROM`, 8192, `6b2bef5d970e54ed204549f58ba6d197a8bfd3cc`, `d7c517ba`, ideal |
| `astrocade.computer_system` | Bally Computer System ROM | optional | no | `Bally Computer System ROM`, 8192, `d84341feec1a0a0e8aa6151b649bc3cf6ef69fbf`, `6eb53e79`, ideal |
| `astrocade.bally_basic` | Bally BASIC cartridge (4K), put in for a 300 baud tape that is started | optional | no | `Bally BASIC`, 4096, `abb85bc19419a1d81c698884f81a53d85806885d`, `90e276aa`, ideal |
| `astrocade.astrobasic` | AstroBASIC cartridge (4K), put in for a 2000 baud tape that is started | optional | no | `AstroBASIC`, 4096, `a2ac8995a6217b7190aa9b18f49261c0ed3c6b5a`, `70514687`, ideal |

## APF M-1000 / Imagination Machine (`apf`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `apf.rom` | APF M-1000 ROM (Rocket Patrol) | **required** | no | `APF M-1000 ROM`, 2048, `1110a234bcad99bd0894ad44c591389d16376ca4`, `cc6ac840`, ideal |
| `apf.basic_low` | APF BASIC cartridge, first part (6800h) | optional | no | `APF BASIC, 6800h`, 4096, `cf11bd975749b88df4d82cd460035cb92563ceff`, `5f30370b`, ideal |
| `apf.basic_high` | APF BASIC cartridge, second part (8000h) | optional | no | `APF BASIC, 8000h`, 8192, `7f98aa482589bf7c5a26d338fec105e797ba43f6`, `a4c69fae`, ideal |
| `apf.rom_modified` | APF ROM modified by W. Lunquist | optional | no | `APF modified ROM`, 4096, `9442349fca8b001a5765e2fe8b84db4ece7886c1`, `f320aba6`, ideal |
| `apf.rom_trash` | APF ROM with the game Trash II | optional | no | `APF Trash II ROM`, 4096, `da4cd8163990adbc5acd3eab604b41e1066bb832`, `3bd8640a`, ideal |

## Compucolor II (`compucolor`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `compucolor.v879` | Compucolor II ROM V8.79 | **required** | no | `V8.79`, 16384, `e5c55da3ac893b8a5a99c8795af3ca72b1645f3f`, `4de8e652`, ideal |
| `compucolor.v678` | Compucolor II ROM V6.78 | optional | no | `V6.78`, 16384, `fe308774aae1294c852fe24017e58d892d880cd3`, `5e559469`, ideal |
| `compucolor.characters` | Compucolor II characters, with graphics | **required** | no | `UF6`, 1024, `be488ef32f54c6e5f551fb84ab12b881aef72dd9`, `7eef135a`, ideal |
| `compucolor.characters_lower` | Compucolor II characters, with lower case | optional | no | `UF7`, 1024, `808e0fc6f2332b4297de190eafcf84668703e2f4`, `2bee7cf6`, ideal |
| `compucolor.timing` | Compucolor II picture timing PROM, which V6.78 reads | optional | no | `UA1`, 32, `ccb056fbc1ec2132f2602217af64d77237494afb`, `27ae54bc`, ideal |

## VideoBrain Family Computer (`videobrain`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `videobrain.resident1` | VideoBrain resident ROM 1 | **required** | no | `UVRES 1N`, 2048, `9776f9b18cd4d7142e58eff45ac5ee4bc1fa5a2a`, `065fe7c2`, ideal |
| `videobrain.resident2` | VideoBrain resident ROM 2 | **required** | no | `RESN2`, 2048, `26c5a25d1289dedf107fa43aa8dfc14692fd9ee6`, `1d85d7be`, ideal |
| `videobrain.expander1` | VideoBrain Expander 1 ROM | optional | no | `Expander 1`, 2048, `e1ac7a9d654c2a70979effc744d98f21d13b4e05`, `dac31abc`, ideal |

## Sage II (`sage2`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sage2.u17` | Sage II ROM 1.2, even bytes (U17) | **required** | no | `sage2.u17`, 4096, `041cd9d4617473d089f31f18cbb375046c3b61bb`, `27e25045`, ideal |
| `sage2.u18` | Sage II ROM 1.2, odd bytes (U18) | **required** | no | `sage2.u18`, 4096, `99436a6d166aa5280c3b2d28355c4d20528fe48c`, `ca9b312d`, ideal |

## Concept (`concept`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `concept.boot8_high` | Corvus Concept boot ROM, Level 8, high bytes | **required** | no | `Corvus Concept boot ROM, Level 8`, 4096, `b20ba18564672196076e46507020c6d69a640a2f`, `ee479f51`, ideal |
| `concept.boot8_low` | Corvus Concept boot ROM, Level 8, low bytes | **required** | no | `Corvus Concept boot ROM, Level 8`, 4096, `de0c7eaacaf4c0652aa45e523cebce2b2993c437`, `acaefd07`, ideal |
| `concept.boot7_high` | Corvus Concept boot ROM, Level 7, high bytes | optional | no | `Corvus Concept boot ROM, Level 7`, 4096, `b12e1580220242d34eafed1b486cebd89e823c8b`, `455abac8`, ideal |
| `concept.boot7_low` | Corvus Concept boot ROM, Level 7, low bytes | optional | no | `Corvus Concept boot ROM, Level 7`, 4096, `0ea12ef13b0d11fcd83b306b3a1bb8014ba910c0`, `107a3830`, ideal |
| `concept.boot6_high` | Corvus Concept boot ROM, Level 6, high bytes | optional | no | `Corvus Concept boot ROM, Level 6`, 4096, `1199a38ef3e94f695e8da6a7c80c6432da3cb80c`, `66b6b259`, ideal |
| `concept.boot6_low` | Corvus Concept boot ROM, Level 6, low bytes | optional | no | `Corvus Concept boot ROM, Level 6`, 4096, `c3278bf23b3b1c35ea1e3da48a05e877862a8345`, `600940d3`, ideal |
| `concept.fdc01` | Corvus Concept: the 8-inch floppy controller's PROM | **required** | no | `ff01`, 32, `b1e1e8a10618588b1b44b3be5d88857497f30b33`, `ad3c1136`, ideal |
| `concept.macsbug_high` | Corvus Concept: MACSBUG 2.0, high bytes | optional | no | `mb20h`, 4096, `88211e5f59887928c557c27cdea674f48bf8eaf7`, `aa357112`, ideal |
| `concept.macsbug_low` | Corvus Concept: MACSBUG 2.0, low bytes | optional | no | `mb20l`, 4096, `3e8b8b5950b5359203c054f94af1fc5b8f0495b9`, `b4b59de9`, ideal |

## Dimension 68000 (`dim68k`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `dim68k.boot_high` | Dimension 68000 boot ROM, high bytes (MC104) | **required** | no | `mc104`, 4096, `43e15d9ebe1c9c1bf1bcfc1be3899a49e6748200`, `14b04575`, ideal |
| `dim68k.boot_low` | Dimension 68000 boot ROM, low bytes (MC103E) | **required** | no | `mc103e`, 4096, `5c4bb79ad22def721a22eb63dd05e0391c8082be`, `4730c902`, ideal |
| `dim68k.chargen` | Dimension 68000 characters (MC105E) | **required** | no | `mc105e`, 4096, `844bfa579293d7c3442fcbfa21bda75fff930394`, `7a09daa8`, ideal |
| `dim68k.keyboard` | Dimension 68000 keyboard: the 8048's program | **required** | no | `20-08048-399`, 1024, `a0a356e355b4df6c9565d186e2c878a6302de1b8`, `558ad86a`, ideal |
| `dim68k.keyboard_table` | Dimension 68000 keyboard: the codes' EPROM (MC114) | **required** | no | `mc114 rev A`, 4096, `d1e87c8ccd17e4e2249fe89f13111ec881b7ebae`, `950542e3`, ideal |

## ABC 1600 (`abc1600`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `abc1600.boot` | ABC 1600 boot ROM (6490356-04) | **required** | no | `boot 6490356-04.1f`, 16384, `86f0681f7ef8dd190b49eda5e781881582e0c2a4`, `9372f6f2`, ideal |
| `abc1600.wrmsk_low` | ABC 1600 mover: the write masks, low bytes (WRMSKL 6490362-01) | **required** | no | `wrmskl 6490362-01.1g`, 4096, `80e2c3757eb7f713018808d6e41ebef612425028`, `bc737538`, ideal |
| `abc1600.wrmsk_high` | ABC 1600 mover: the write masks, high bytes (WRMSKH 6490363-01) | **required** | no | `wrmskh 6490363-01.1j`, 4096, `7155a993adcf08a5a8a2f22becf9fd66fda698be`, `6b7c9f0b`, ideal |
| `abc1600.shinf` | ABC 1600 mover: the shifts (SHINF 6490361-01) | **required** | no | `shinf 6490361-01.1f`, 512, `29bf49c64e7cc7592e88cde2768ac57c7ce5e085`, `20260f8f`, ideal |
| `abc1600.drmsk_low` | ABC 1600 mover: the word mixer's masks, low bytes (DRMSKL 6490359-01) | **required** | no | `drmskl 6490359-01.1k`, 32, `0acf67700d6227f4b315cf8fb0fb31c0e7fb9496`, `6e71087c`, ideal |
| `abc1600.drmsk_high` | ABC 1600 mover: the word mixer's masks, high bytes (DRMSKH 6490358-01) | **required** | no | `drmskh 6490358-01.1l`, 32, `d8575c0335d6021cbb5f7bcd298b41c35294a80a`, `a4a9a9dc`, ideal |
| `abc1600.keyboard` | ABC 99 keyboard: the keys' 8035 (106819-09) | **required** | no | `106819-09.z3`, 4096, `fa2ce8e0216a433f9bbad0bdd6e3dc0b540f03b7`, `ffe32a71`, ideal |
| `abc1600.keyboard_mouse` | ABC 99 keyboard: the mouse's 8035 (107268-64) | **required** | no | `107268-64.z6`, 2048, `0c1d9e320f82df05f4804992ef6f6f6cd20623f3`, `e33683ae`, ideal |

## Gamate (`gamate`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gamate.bios` | Gamate BIOS: the UMC ICASC00002 or the BIT ICASC00001 | **required** | no | `gamate_bios_umc.bin`, 4096, `ea449dc607601f9a68d855ad6ab53800d2e99297`, `07090415`, ideal<br>`gamate_bios_bit.bin`, 4096, `4e9dfbfe916ca485530ef4221593ab68738e2217`, `03a5f3a7`, ideal |
| `gamate.bios_umc` | Gamate BIOS, UMC ICASC00002 (what the BIOS setting asks for) | optional | no | `gamate_bios_umc.bin`, 4096, `ea449dc607601f9a68d855ad6ab53800d2e99297`, `07090415`, ideal |
| `gamate.bios_bit` | Gamate BIOS, BIT ICASC00001 (what the BIOS setting asks for) | optional | no | `gamate_bios_bit.bin`, 4096, `4e9dfbfe916ca485530ef4221593ab68738e2217`, `03a5f3a7`, ideal |

## PC Engine (`pcengine`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pcengine.jp30` | Super System Card 3.0 (Japan) | optional | no | `jp30.pce`, 262144, `79f5ff55dd10187c7fd7b8daab0b3ffbd1f56a2c`, `6d9a73ef`, ideal |
| `pcengine.us30` | Super System Card 3.0 (US) | optional | no | `us30.pce`, 262144, `d02611d99921986147c753df14c7349b31d71950`, `2b5b75fe`, ideal |
| `pcengine.jp21` | System Card 2.1 (Japan) | optional | no | `jp21.pce`, 262144, `88da02e2503f7c32810f5d93a34849d470742b6d`, `283b74e0`, ideal |
| `pcengine.jp20` | System Card 2.0 (Japan) | optional | no | `jp20.pce`, 262144, `f92ea593c8a935f58f8e1c3b2fc730951ec4fa71`, `52520bc6`, ideal |
| `pcengine.us20` | System Card 2.0 (US) | optional | no | `us20.pce`, 262144, `2bea3dac98f84b2f2f469fa77ea720b8770d598d`, `ff2a5ec3`, ideal |
| `pcengine.jp10` | System Card 1.0 (Japan) | optional | no | `jp10.pce`, 262144, `a39a66da7de6ba94ab84d04eef7afeec7d4ee66a`, `3f9f95a4`, ideal |
| `pcengine.express` | Games Express CD Card | optional | no | `express.pce`, 32768, `014881a959e045e00f4db8f52955200865d40280`, `51a12d90`, ideal |
| `pcengine.laseractive_jp` | LaserActive, NEC's module, Japan: the boot ROM | optional | no | `LaserActive PAC-N1 (Japan) (v1.02).bin`, 524288, `6973e2593e66fd21627fedccec98d4a364afaaff`, `a8cb694c`, ideal<br>`LaserActive PCE-LP1 (Japan) (v1.02).bin`, 524288, `c1b9202cbe072db12114b223a9ba5374b30718fb`, `76116a02`, ideal |
| `pcengine.laseractive` | LaserActive, NEC's module, America: the boot ROM | optional | no | `LaserActive PAC-N10 (US) (v1.02).bin`, 524288, `f7412aa822d70a55b2ff3d7095137263dc54f6b6`, `01223dd5`, ideal |

## Jukebox (`jukebox`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `c64.kernal` | C64 KERNAL | optional | no | `KERNAL 901227-03`, 8192, `1d503e56df85a62fee696e7618dc5b4e781df1bb`, `dbe3e7c7`, ideal |
| `c64.basic` | C64 BASIC V2 | optional | no | `BASIC 901226-01`, 8192, `79015323128650c742a3694c9429aa91f355905e`, `f833d117`, ideal |
| `c64.chargen` | C64 character ROM | optional | yes | `Character ROM 901225-01`, 4096, `adc7c31e18c7c7413d54802ef2f4193da14711aa`, `ec4272ee`, ideal<br>`MEGA65 Open ROMs character set`, 4096, `466e399a5e994b52f6cef6019b32b9f6b504cd14`, `dcf078e5`, acceptable |
| `c64.openroms_kernal` | MEGA65 Open ROMs KERNAL | optional | yes | `Open ROMs KERNAL (generic)`, 8192, `2ecf1bf1553bf77ba8a007a18a1a7c291d215b33`, `bfbf388e`, acceptable |
| `c64.openroms_basic` | MEGA65 Open ROMs BASIC | optional | yes | `Open ROMs BASIC (generic)`, 8192, `4468852d4fde3394ca750f45d1c83914e218dac5`, `e2c7a8b3`, acceptable |

## Vectrex (`vectrex`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vectrex.rom` | Vectrex ROM | **required** | no | `Vectrex ROM`, 8192, `65d07426b520ddd3115d40f255511e0fd2e20ae7`, `ba13fb57`, ideal |
| `vectrex.rom_intl` | Vectrex ROM, Europe | optional | no | `Vectrex ROM (284001-1)`, 8192, `77a220d5d98846b606dff608f7b5d00183ec3bab`, `6d2bd167`, ideal |

## My Vision (`myvision`)

This core uses no firmware.

## PV-1000 (`pv1000`)

This core uses no firmware.

## Super Cassette Vision (`scv`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `scv.rom` | Processor ROM (uPD7801G) | **required** | no | `uPD7801G`, 4096, `6e89d1227581c76441a53d605f9e324185f1da33`, `7ac06182`, ideal |
| `scv.characters` | Characters of the Epoch TV-1 | **required** | no | `Epoch TV-1, copied from the screen`, 1024, `40b4e44838c35191f115437a14f200f052e71509`, `db521533`, acceptable |
| `scv.sound` | Sound ROM (uPD1771C-017) | **required** | no | `uPD1771C-017`, 1024, `e777217c622331677ac1d6520a741d48ad9133c0`, `975bd68d`, ideal |

## TV Boy (`ctvboy`)

This core uses no firmware.

## Game Pocket Computer (`gamepock`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gamepock.rom` | Processor ROM (uPD78C06) | **required** | no | `uPD78C06AG`, 4096, `9c7731b5ead721d2cc7f7e2655c5fed9e56db8b0`, `ee1ea65d`, ideal |

## BBC Bridge Companion (`bbcbc`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `bbcbc.rom` | System ROM | **required** | no | `br_4_1.ic3 + br_4_2.ic4`, 16384, `3ff9578dfa8600ff74da7a585dc018cd73143eeb`, `f573df4c`, ideal |

## Mark III and Master System (`sms`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `sms.bios_13` | Console ROM: Master System, 1.3 | optional | no | `mpr-10052`, 8192, `c315672807d8ddb8d91443729405c766dd95cae7`, `0072ed54`, ideal |
| `sms.bios_20` | Console ROM: Master System, European, 2.0 | optional | no | `mpr-10883`, 8192, `fc7eb9141f38c92bf98d9134816f64b45e811112`, `b3d854f8`, ideal |
| `sms.bios_j21` | Console ROM: Master System, Japanese, 2.1 | optional | no | `mpr-11124`, 8192, `a8c1b39a2e41137835eda6a5de6d46dd9fadbaf2`, `48d44a13`, ideal |
| `sms.bios_hangon_safari` | Console ROM: 2.4, with Hang On and Safari Hunt | optional | no | `mpr-11459a`, 131072, `9e179392cd416af14024d8f31c981d9ee9a64517`, `91e93385`, ideal |
| `sms.bios_hangon` | Console ROM: 3.4, with Hang On | optional | no | `mpr-11458`, 131072, `51fd6d7990f62cd9d18c9ecfc62ed7936169107e`, `8edf7ac6`, ideal |
| `sms.bios_missile` | Console ROM: 4.4, with Missile Defense 3-D | optional | no | `missiled.rom`, 131072, `aa92ae576ca670b00855e278378d89e9f85e0351`, `e79bb689`, ideal |
| `sms.bios_alexkidd` | Console ROM: with Alex Kidd in Miracle World | optional | no | `mpr-12808`, 131072, `3af7b66248d34eb26da40c92bf2fa4c73a46a051`, `cf4a09ea`, ideal |
| `sms.bios_alexkidd_kr` | Console ROM: Korean, with Alex Kidd in Miracle World | optional | no | `akbioskr.rom`, 131072, `2feafd8f1c40fdf1bd5668f8c5c02e5560945b17`, `9c5bad91`, ideal |
| `sms.bios_sonic` | Console ROM: with Sonic the Hedgehog | optional | no | `sonbios.rom`, 262144, `6aca0e3dffe461ba1cb11a86cd4caf5b97e1b8df`, `81c3476b`, ideal |
| `sms.bios_gear` | Console ROM: Game Gear, with the line on Sega's licence | optional | no | `majbios.rom`, 1024, `914aa165e3d879f060be77870d345b60cfeb4ede`, `0ebea9d4`, ideal |

## Atari 7800 (`atari7800`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atari7800.bios` | Console ROM | optional | no | `7800.u7`, 4096, `d9d134bb6b36907c615a594cc7688f7bfcef5b43`, `5d13730c`, ideal<br>`c300558-001a.u7`, 16384, `14584b1eafe9721804782d4b1ac3a4a7313e455f`, `a0e10edf`, acceptable |
| `atari7800.bios_pal` | Console ROM (Europe, with Asteroids) | optional | no | `c300558-001b.u7`, 16384, `5a140136a16d1d83e4ff32a19409ca376a8df874`, `d5b61170`, ideal |
| `atari7800.hsc` | High Score Cartridge | optional | no | `hiscore.bin`, 4096, `a3af676991391a6dd716c79022d4947206b78164`, `9be408d3`, ideal |

## Video Art (`videoart`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `videoart.rom` | Processor's ROM | **required** | no | `ljd091.u6`, 4096, `dec751069a6713ec2e033aed5657378ccfcddebb`, `111ad7d4`, ideal |

## Socrates (`socrates`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `socrates.rom` | Socrates (America) | **required** | no | `27-00817-000-000.u1`, 262144, `4fd1ff7f78b5dd2582d5de6f30633e4e4f34ca8f`, `80f5aa20`, ideal |
| `socrates.rom_saitout` | Socrates Saitout (Canada) | optional | no | `27-00884-001-000.u1`, 262144, `9ffc67b2721683b2536727d0592798fbc4d061cb`, `042d9d21`, ideal |
| `socrates.rom_weiss` | Yeno Professor Weiss-Alles (Germany) | optional | no | `27-00885-000-000.u1`, 262144, `a99011ee6a1ef63461c00d062278951252f117db`, `fcaf8850`, ideal<br>`lh53216d.u1`, 262144, `b80574a3abacf18133dacb9d3a8d9e2916730423`, `6e801762`, acceptable |
| `socrates.speech_english_internal` | Speech module, English: in the chip | optional | no | `speech_eng_internal.bin`, 8192, `78b4631fc3b1c038e14911047f9edd6c4e8bae58`, `edc1fb3f`, ideal |
| `socrates.speech_english_1` | Speech module, English: serial ROM 1 | optional | no | `speech_eng_vsm1.bin`, 16384, `33af6a21ba6d826071c9d48557b1c9012752570b`, `888e3ddd`, ideal |
| `socrates.speech_english_2` | Speech module, English: serial ROM 2 | optional | no | `speech_eng_vsm2.bin`, 16384, `3dfa853b02df756a9b72def94a39310992ee11c7`, `de4ac89d`, ideal |
| `socrates.speech_english_3` | Speech module, English: serial ROM 3 | optional | no | `speech_eng_vsm3.bin`, 16384, `ffcb1d633ca6bffc7f481ec505da447e5b847f16`, `972384aa`, ideal |
| `socrates.speech_french_internal` | Speech module, French: in the chip | optional | no | `speech_fra_internal.bin`, 8192, `43a3ac3f8206a3bd11d9ac8bac1e93031f935523`, ideal |
| `socrates.speech_french_1` | Speech module, French: serial ROM 1 | optional | no | `speech_fra_vsm1.bin`, 16384, `a2738a017b8257fe0f82731883e90d87a7232560`, ideal |
| `socrates.speech_german_internal` | Speech module, German: in the chip | optional | no | `speech_ger_internal.bin`, 8192, `8ef128561a846762a20e3fe9513a4a22aaadc7f6`, `5ff0fdc6`, ideal |
| `socrates.speech_german_1` | Speech module, German: serial ROM 1 | optional | no | `speech_ger_vsm1.bin`, 16384, `0290844619dbdf336757003aaab3ffd0a75b7ee9`, `a979a00b`, ideal |

## Famicom / NES (`nes`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `nes.disksystem` | Disk System ROM (for the model with it) | optional | no | `rp2c33a-01a.bin`, 8192, `57fe1bdee955bb48d357e463ccbf129496930b62`, `5e607dcf`, ideal<br>`rp2c33-01.bin, the first ones`, 8192, `af5af53f66982e749643fdf8b2acbb7d4d3ed229`, `1c7ae5d5`, acceptable |
| `nes.twinfamicom` | Twin Famicom's disk ROM (for that model) | optional | no | `rp2c33a-02.bin`, 8192, `e4e41472c454f928e53eb10e0509bf7d1146ecc1`, `4df24a6c`, ideal |

## Mega Drive (`megadrive`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `megadrive.tmss` | Mega Drive: the licence check's ROM | optional | no | `tmss_usa.bin`, 16384, `453fca4e1db6fae4a10657c4451bccbb71955628`, `5f5e64eb`, ideal |
| `megadrive.megacd` | Mega-CD, Europe: the boot ROM | optional | no | `megacd_model1_bios_1_00_e.bin`, 131072, `f891e0ea651e2232af0c5c4cb46a0cae2ee8f356`, `529ac15a`, ideal |
| `megadrive.segacd` | Sega CD: the boot ROM | optional | no | `mpr-15045b.bin`, 131072, `f4f315adcef9b8feb0364c21ab7f0eaf5457f3ed`, `c6d10268`, ideal |
| `megadrive.megacd_jp` | Mega-CD, Japan: the boot ROM | optional | no | `mpr-14837.bin`, 131072, `204758d5a64c24e96e1a9fe6bd82e1878fef7ade`, `4be18ff6`, ideal<br>`mpr-14088h.bin`, 131072, `bbf729a1aaa1667b783749299e1ad932aaf5f253`, `3773d5aa`, ideal<br>`epr-14088e.bin`, 131072, `4846f448160059a7da0215a5df12ca160f26dd69`, `9d2da8f2`, ideal<br>`mpr-14088c.bin`, 131072, `d60cb5a53f26d6b13e354bc149217587f2301718`, `03134289`, ideal<br>`epr-14088b.bin`, 131072, `27d11c3836506f01ee81cd142c0cd8b51abebbd2`, `69ed6ccd`, ideal<br>`epr-14088d.bin`, 131072, `e13666c76fa0a2e94e2f651b26b0fd625bf55f07`, `dfa95ee9`, ideal<br>`100c.bin`, 131072, `f30d109d1c2f7c9feaf38600c65834261db73d1f`, `41af44c4`, ideal<br>`epr-14536h.bin`, 131072, `e4193c6ae44c3cea002707d2a88f1fbcced664de`, `550f30bb`, ideal |
| `megadrive.segacd2` | Sega CD, second model: the boot ROM | optional | no | `mpr-15764-t.bin`, 131072, `328a3228c29fba244b9db2055adc1ec4f7a87e6b`, `2e49d72c`, ideal<br>`us_scd2_930314.bin`, 131072, `5a8c4b91d3034c1448aac4b5dc9a6484fce51636`, `8af65f58`, ideal<br>`segacd_model2_bios_2_00w_u.bin`, 131072, `5adb6c3af218c60868e6b723ec47e36bbdf5e6f0`, `9f6f6276`, ideal<br>`segacd_model2_bios_2_00_u.bin`, 131072, `bd3ee0c8ab732468748bf98953603ce772612704`, `340b4be4`, ideal |
| `megadrive.megacd2` | Mega-CD II, Europe: the boot ROM | optional | no | `mpr-15811-t.bin`, 131072, `aa4bb1803b06714fbc04d8a209161876796dd511`, `391a80d2`, ideal<br>`mpr-15512a.bin`, 131072, `67bf3970ca5a05fd5ce3d6c446789c5d971b98a4`, `53f1757c`, ideal<br>`mpr-15512.bin`, 131072, `939f173cadc41e996a3c34498da1bf55e7e18ff8`, `cb76f114`, ideal |
| `megadrive.megacd2_jp` | Mega-CD 2, Japan: the boot ROM | optional | no | `mpr-15398.bin`, 131072, `4d1251a6973d932e734ae5e8c6b9b55eb40e4143`, `1e4344e6`, ideal |
| `megadrive.wondermega` | Wondermega: the boot ROM | optional | no | `g301.bin`, 131072, `3fc9358072f74bd24e3e297ea11b2bf15a7af891`, `d21fe71d`, ideal |
| `megadrive.wondermega2` | Wondermega M2: the boot ROM | optional | no | `wondermega_m2_bios_2_00_j.bin`, 131072, `b3f32e409bd5508c89ed8be33d41a58d791d0e5d`, `2b19972f`, ideal |
| `megadrive.xeye` | X'Eye: the boot ROM | optional | no | `g304.bin`, 131072, `651f14d5a5e0ecb974a60c0f43b1d2006323fb09`, `290f8e33`, ideal |
| `megadrive.cdx` | CDX: the boot ROM | optional | no | `segacdx_bios_2_21_u.bin`, 131072, `2b125c0545afa089b617f2558e686ea723bdc06e`, `d48c44b5`, ideal |
| `megadrive.multimega` | Multi-Mega: the boot ROM | optional | no | `opr-16140.bin`, 131072, `75548ac9aaa6e81224499f9a1403b2b42433f5b7`, `aacb851e`, ideal<br>`multimega_bios_2_21_e.bin`, 131072, `73fc9c014ad803e9e7d8076b3642a8a5224b3e51`, `34d3cce1`, ideal |
| `megadrive.csdg1m` | CSD-G1M: the boot ROM | optional | no | `mpr-15768-t.bin`, 131072, `219d284dcf63ce366a4dc6d1ff767a0d2eea283d`, `8052c7a0`, ideal |
| `megadrive.laseractive` | LaserActive, Sega's module, America: the boot ROM | optional | no | `laseractive_bios_1_04_u.bin`, 131072, `aa811861f8874775075bd3f53008c8aaf59b07db`, `50cd3d23`, ideal<br>`laseractive_bios_1_02_u.bin`, 131072, `8af162223bb12fc19b414f126022910372790103`, `3b10cf41`, ideal |
| `megadrive.laseractive_jp` | LaserActive, Sega's module, Japan: the boot ROM | optional | no | `laseractive_bios_1_05_j.bin`, 131072, `f7101b40cae0484a0f43f3bbee2d55033ff1e3ec`, `1493522c`, ideal<br>`laseractive_bios_1_02_j.bin`, 131072, `26237b333db4a4c6770297fa5e655ea95840d5d9`, `00eedb3a`, ideal<br>`laseractive_bios_1_01_j.bin`, 131072, `bc746df0c5d2b779ca41a94954b60d6ac6a7c2a3`, `24ad336e`, ideal |
| `megadrive.32x_vectors` | 32X: the 68000's vectors | optional | no | `32x_g_bios.bin`, 256, `dbebd76a448447cb6e524ac3cb0fd19fc065d944`, `5c12eae8`, ideal |
| `megadrive.32x_master` | 32X: the first SH-2's boot ROM | optional | no | `32x_m_bios.bin`, 2048, `1e5b0b2441a4979b6966d942b20cc76c413b8c5e`, `dd9c46b8`, ideal<br>`32x_m_bios_sdk.bin`, 2048, `ed73a47f186b373b8eff765f84ef26c3d9ef6cb0`, `c7102c53`, ideal |
| `megadrive.32x_slave` | 32X: the second SH-2's boot ROM | optional | no | `32x_s_bios.bin`, 1024, `4103668c1bbd66c5e24558e73d4f3f92061a109a`, `bfda1fe5`, ideal |

The Mega-CD's names are MAME's; an image with the two bytes of each word exchanged is as good. They are not to be had freely: files of one's own
go into `userdata/firmware/megadrive/`.

## Game Boy (`gameboy`)

What each console runs first: the logo, two tones and the check of the cartridge; the Color's also chooses the colours for older games. Without
the file a cartridge starts at once, as that program would leave it.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gameboy.dmg_boot` | Boot ROM: Game Boy | optional | no | `dmg_boot.bin`, 256, `4ed31ec6b0b175bb109c0eb5fd3d193da823339f`, `59c8598e`, ideal |
| `gameboy.mgb_boot` | Boot ROM: Game Boy Pocket and Light | optional | no | `mgb_boot.bin`, 256, `4e68f9da03c310e84c523654b9026e51f26ce7f0`, `e6920754`, ideal |
| `gameboy.cgb_boot` | Boot ROM: Game Boy Color | optional | no | `cgb_boot.bin`, 2304, `1293d68bf9643bc4f36954c1e80e38f39864528d`, `41884e46`, ideal |

## Atari Lynx (`atarilynx`)

The 512 bytes in Mikey that decipher a card's loader and start it, and ask for a card if there is none. Without the file the core deciphers the loader
itself. The folder is `atarilynx`, as `lynx` is Camputers' computer.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `atarilynx.boot` | Boot ROM | optional | no | `lynxa.bin`, 512, `e4ed47fae31693e016b081c6bda48da5b70d7ccb`, `0d973c9d`, ideal<br>`lynx.bin`, 512, `de60f2263851bbe10e5801ef8f6c357a4bc077e6`, `e1ffecb6`, acceptable |

## Hartung Game Master (`gamemaster`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gamemaster.rom` | Processor ROM (uPD78C11) | **required** | no | `uPD78C11AG E19`, 4096, `05d73638dea9657ccc2791c0202d9074a4782c1e`, `05cc45e5`, ideal |

Not to be had freely: a file of one's own goes into `userdata/firmware/gamemaster/`.

## Welback Mega Duck (`megaduck`)

This core uses no firmware.

## Neo Geo (`neogeo`)

The console's own ROM, 128K, one for each model: it starts the cartridges and has the routines that they call. The files are as MAME's `aes` set has
them, with the low byte of a word first.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `neogeo.export` | Neo Geo (America and Europe): the console's ROM | **required** | no | `neo-epo.bin`, 131072, `1b3b22092f30c4d1b2c15f04d1670eb1e9fbea07`, `d27a71f1`, ideal |
| `neogeo.japan` | Neo Geo (Japan): the console's ROM | optional | no | `neo-po.bin`, 131072, `4e4a440cae46f3889d20234aebd7f8d5f522e22c`, `16d0c132`, ideal |
| `neogeo.universe` | Neo Geo: the Universe BIOS | optional | no | `uni-bios_4_0.rom`, 131072, `938a0bda7d9a357240718c2cec319878d36b8f72`, `a7aab458`, ideal<br>`uni-bios_3_3.rom`, 131072, `0ad92efb0c2338426635e0159d1f60b4473d0785`, `24858466`, ideal<br>`uni-bios_3_2.rom`, 131072, `c92f18c3f1edda543d264ecd0ea915240e7c8258`, `a4e8b9b3`, ideal<br>`uni-bios_3_1.rom`, 131072, `29329a3448c2505e1ff45ffa75e61e9693165153`, `0c58093f`, ideal<br>`uni-bios_3_0.rom`, 131072, `97a5eff3b119062f10e31ad6f04fe4b90d366e7f`, `a97c89a9`, ideal<br>`uni-bios_2_3.rom`, 131072, `5b02900a3ccf3df168bdcfc98458136fd2b92ac0`, `27664eb5`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/neogeo/`. The table of the sprites' heights (`000-lo.lo`) isn't needed, as the
core works it out. The Universe BIOS isn't ours to ship either; it is used when "Console's ROM" is set to it.

## Super Nintendo (`snes`)

A program of our own stands in for the sound unit's boot ROM.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `snes.ipl` | Super Nintendo: the sound unit's boot ROM (without it, a program of ours does the same) | optional | no | `spc700.rom`, 64, `97e352553e94242ae823547cd853eecda55c20f0`, `44bb3a40`, ideal |
| `snes.sufami` | Super Nintendo: Bandai's Sufami Turbo, for its small cartridges | optional | no | `sufami.sfc`, 262144, `ef86ea192eed03d5c413fdbbfd46043be1d7a127`, `9b4ca911`, ideal |
| `snes.bsx` | Super Nintendo: the Satellaview's cartridge, for its memory packs | optional | no | `bsx.sfc`, 1048576, `604556b2e62860af18db5a77f2956ebc75450020`, `f51f07a0`, ideal |
| `snes.sgb` | Super Nintendo: the Super Game Boy, for the Game Boy's cartridges | optional | no | `sgb.sfc`, 262144, `973e10840db683cf3faf61bd443090786b3a9f04`, `8a4a174f`, ideal |
| `snes.sgb2` | Super Nintendo: the Super Game Boy 2, for the Game Boy's cartridges | optional | no | `sgb2.sfc`, 524288, `e5b2922ca137051059e4269b236d07a22c07bc84`, `cb176e45`, ideal |
| `snes.dsp1` | Super Nintendo: the DSP-1's program (Super Mario Kart, Pilotwings) | optional | no | `dsp1b.bin`, 10240, `3a218b0e4572a8eba6d0121b17fdac9529609220`, `453557e0`, ideal<br>`dsp1.bin`, 10240, `0a03ccb1fd2bea91151c745a4d1f217ae784f889`, `2838f9f5`, ideal |
| `snes.dsp2` | Super Nintendo: the DSP-2's program (Dungeon Master) | optional | no | `dsp2.bin`, 10240, `06dd9fcb118d18f6bbe234e013cb8780e06d6e63`, `8e9fbd9b`, ideal |
| `snes.dsp3` | Super Nintendo: the DSP-3's program (SD Gundam GX) | optional | no | `dsp3.bin`, 10240, `1b133741fad810eb7320c21ecfdd427d25a46da1`, `6b86728a`, ideal |
| `snes.dsp4` | Super Nintendo: the DSP-4's program (Top Gear 3000) | optional | no | `dsp4.bin`, 10240, `76fd25f7dc26c3b3f7868a3aa78c7684068713e5`, `ce0c7783`, ideal |
| `snes.st010` | Super Nintendo: the ST010's program (F1 ROC II) | optional | no | `st010.bin`, 69632, `cc1984e989cb94e3dcbb5f99e085b5414e18a017`, `aa11ee2d`, ideal |
| `snes.st011` | Super Nintendo: the ST011's program (Hayazashi Nidan Morita Shougi) | optional | no | `st011.bin`, 69632, `1375b8c1efc8cae4962b57dfe22f6b78e1ddacc8`, `34d2952c`, ideal |
| `snes.st018` | Super Nintendo: the ST018's program (Hayazashi Nidan Morita Shougi 2) | optional | no | `st018.bin`, 163840, `91383b92745cc7cc4f15409ac5bc2c2f699a43f1`, `5c403cc5`, ideal |
| `snes.cx4` | Super Nintendo: the Cx4's table (Mega Man X2 and X3) | optional | no | `cx4.bin`, 3072, `a002f4efba42775a31185d443f3ed1790b0e949a`, `b6e76a6a`, ideal |
| `snes.sgb_boot` | Super Game Boy: the Game Boy's boot ROM (without it, the cartridge starts at once) | optional | no | `sgb_boot.bin`, 256, `aa2f50a77dfb4823da96ba99309085a3c6278515`, `ec8a83b9`, ideal |
| `snes.sgb2_boot` | Super Game Boy 2: the Game Boy's boot ROM (without it, the cartridge starts at once) | optional | no | `sgb2_boot.bin`, 256, `93407ea10d2f30ab96a314d8eca44fe160aea734`, `53d0dd63`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/snes/`.

## Philips CD-i (`cdi`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cdi.220` | Philips CD-i 220 (Europe, 50 Hz): the player's ROM | **required** | no | `cdi220b.rom`, 524288, `53360a1f21ddac952e95306ced64186a3fc0b93e`, `279683ca`, ideal |
| `cdi.200` | Philips/Magnavox CD-i 200 (America, 60 Hz): the player's ROM | optional | no | `cdi200.rom`, 524288, `d961de803c89b3d1902d656ceb9ce7c02dccb40a`, `40c4e6b9`, ideal |

The names are those in MAME's `cdimono1` set. Not to be had freely: files of one's own go into `userdata/firmware/cdi/`.

## Sega Pico (`pico`)

This core uses no firmware.

## Tandy VIS (`vis`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vis.rom0` | VIS ROM, first half: Modular Windows | **required** | no | `p513bk0b.bin`, 524288, `04260ef1e65e482c9c49d25ace40e22487d6aab9`, `364e3f74`, ideal |
| `vis.rom1` | VIS ROM, second half: Modular Windows and the BIOS | **required** | no | `p513bk1b.bin`, 524288, `a0262109e10a07a11eca43371be9978fff060bc5`, `e18239c4`, ideal |

## 3DO (`threedo`)

Each model needs its own system ROM of 1M: `panafz1.bin` (Panasonic FZ-1), `panafz10.bin` (Panasonic FZ-10), `goldstar.bin` (GoldStar GDO-101M) or `sanyotry.bin` (Sanyo TRY). The TRY also takes the characters' ROM, `panafz1j-kanji.bin`; it runs without it. MAME's set `3do` has the first four.

## Atari Jaguar (`jaguar`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `jaguar.boot` | Jaguar: the boot ROM | **required** | no | `jagboot.rom`, 131072, `f8991b0c385f4e5002fa2a7e2f5e61e8c5213356`, `fb731aaa`, ideal |
| `jaguar.wave` | Jaguar: the waves in Jerry's ROM | optional | no | `jagwave.rom`, 4096, `58117e11fd6478c521fbd3fdbe157f39567552f0`, `7a25ee5b`, ideal |
| `jaguar.cd` | Jaguar CD: the unit's own ROM, for the models with it | optional | no | `jag_cd.bin`, 262144, `73883e7a6e9b132452436f7ab1aeaeb0776428e5`, `687068d5`, ideal<br>`jagdevcd.bin`, 262144, `d61b7b5912118f114ef00cf44966a5ef62e455a5`, `55a0669c`, ideal |

The names are those in MAME's `jaguar` and `jaguarcd` sets. Not to be had freely: files of one's own go into `userdata/firmware/jaguar/`.

## Nintendo 64 (`n64`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `n64.pif.ntsc` | Nintendo 64 NTSC PIF | optional | no | `pif.ntsc.rom`, 1984, `b7a0070cbe4b9bcaa08ec0b76b8c4955b2ae535a`, `0aa20b09`, ideal |
| `n64.pif.pal` | Nintendo 64 PAL PIF | optional | no | `pif.pal.rom`, 1984, `15c23c3b671a8828302603f30c81d464b24a7fb1`, `d6650859`, ideal |

Without the matching ROM the console starts at the cartridge's boot code.
See [Nintendo 64](n64.md) for the differences at power on.

## Lexicon LK-3000 (`lk3000`)

This core uses no firmware.

## Cassette Vision (`cassvisn`)

This core uses no firmware.

## Sony PlayStation and PS one (`psx`)

Put your own 512 KiB BIOS in `userdata/firmware/psx/`. Vitrine also reads
the BIOS from `psj.zip`, `psu.zip`, `pse.zip` or `psa.zip`. See the
[PlayStation firmware table](psx.md#firmware-and-programs) for filenames,
SHA-1 values and models. The default SCPH-5501 uses `ps-30a.bin`.
Automatic disc selection also uses `ps-30j.bin` for Japanese games and
`ps-30e.bin` for European games. Standalone programs need the BIOS too.

## Neo Geo CD (`neogeocd`)

Each model needs its own ROM of 512K, with the low byte of a word first: `top-sp1.bin` (top loader), `front-sp1.bin` (front loader) or `neocd.bin` (CDZ). MAME's sets `neocd` and `neocdz` have them. Not to be had freely: files of one's own go into `userdata/firmware/neogeocd/`.

## CPS Changer (`cpschanger`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cpschanger.qsound` | CPS Changer: the QSound chip's ROM, for the sound of Warriors of Fate and the Muscle Bombers | optional | no | `dl-1425.bin`, 24576, `555f50fe5cdf127619da7d854c03f4a244a0c501`, `d6cf5ef5`, ideal |

MAME's set `qsound` has it. Not to be had freely: a file of one's own goes into `userdata/firmware/cpschanger/`.

## WonderSwan (`wonderswan`)

What each console runs first: its maker's name, and the owner's name and birthday if Start is held. Without the file a cartridge starts at once, as
that program would leave it.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `wonderswan.boot` | WonderSwan boot ROM | optional | no | `boot.rom`, 4096, `4015bcacea76bb0b5bbdb13c5358f7e1abb986a1`, `7f35f890`, ideal |
| `wonderswan.color_boot` | WonderSwan Color boot ROM | optional | no | `boot.rom`, 8192, `c5ad0b8af45d762662a69f50b64161b9c8919efb`, `cb06d9c3`, ideal |
| `wonderswan.crystal_boot` | SwanCrystal boot ROM | optional | no | `boot.rom`, 8192, `8270c4a72624692842a3cb9f195058f2ffba48c5`, `0b382c81`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/wonderswan/`, under any names.

## Neo Geo Pocket (`ngp`)

Each console's own program. Games call it, so there is no doing without.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `ngp.bios` | Neo Geo Pocket ROM | **required** | no | `ngp_bios.ngp`, 65536, `2f6429b68446536d8b03f35d02f1e98beb6460a0`, `6232df8d`, ideal |
| `ngp.color_bios` | Neo Geo Pocket Color ROM | **required** | no | `ngpcbios.rom`, 65536, `edc13192054a59be49c6d55f83b70e2510968e86`, `6eeb6f40`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/ngp/`, under any names.

## Game.com (`gamecom`)

The processor's own ROM and the console's program. Both models need both.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gamecom.internal` | Game.com processor ROM | **required** | no | `internal.bin`, 4096, `03368237e8fed4a8724f3b4a1596cf4b17c96d33`, `a0cec361`, ideal |
| `gamecom.external` | Game.com console ROM | **required** | no | `external.bin`, 262144, `97f782e72d738f4d7b861363266bf46b438d9b50`, `e235a589`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/gamecom/`.

## R-Zone (`rzone`)

Each cartridge's program, melody and the drawing of its display, from MAME's sets of the same names.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rzone.rzbatfor` | R-Zone: Batman Forever: program | **required** | no | `12_02.program`, 4096, `b356ff80b628244da588b4748404b78d7a57eccd`, `27abdb52`, ideal |
| `rzone.rzbatfor.melody` | R-Zone: Batman Forever: melody | **required** | no | `12_02.melody`, 256, `f0706c5100c090c65fcb2d768b5a5b4a55b29e04`, `d794746c`, ideal |
| `rzone.rzbatfor.lcd` | R-Zone: Batman Forever: drawing of the display | **required** | no | `rzbatfor.svg`, 652556, `31a2a1e9209c0f77dbc268cddbfa4a67478734a7`, `4d850489`, ideal |
| `rzone.rztoshden` | R-Zone: Battle Arena Toshinden: program | optional | no | `ml4`, 4096, `f94e4a17ffe90adcc6046070034be9b777f72288`, `282c641f`, ideal |
| `rzone.rztoshden.lcd` | R-Zone: Battle Arena Toshinden: drawing of the display | optional | no | `rztoshden.svg`, 857474, `4f040d3c7dc06d66b4f06942e610a64c11e5cd4d`, `e4340f84`, ideal |
| `rzone.rzindy500` | R-Zone: Indy 500: program | optional | no | `10_22`, 4096, `64264499d45a566fa9a0801c20e7fa27eac18da6`, `99a746d0`, ideal |
| `rzone.rzindy500.lcd` | R-Zone: Indy 500: drawing of the display | optional | no | `rzindy500.svg`, 533411, `014b9123d81fba1488b4a22a6b6fd0c09e22c1ea`, `cfc85677`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/rzone/`.

## Design Master Denshi Mangajuku (`mangajuku`)

The ROM inside the processor, with the drawing program.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `mangajuku.internal` | Design Master Denshi Mangajuku processor ROM | **required** | no | `h8_328_hd6433288f8_l04.ic1`, 24576, `b958b0bc27f18b7dda4fe852b3fd070a66586edb`, `2c6b8fb0`, ideal |

Not to be had freely: files of one's own go into `userdata/firmware/mangajuku/`.

## Visual Memory (`vmu`)

The chip's ROM of 64K, from MAME's set `svmu`. One English one is needed; a Japanese one only for the setting Language.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vmu.bios` | Visual Memory ROM, America and Europe | **required** | no | `en1005-19991026-315-6208-05.bin`, 65536, `6242320d705c156f8369969d6caa8c737f01e4f3`, `c825003a`, ideal<br>`en1005-19990428-315-6124-07.bin`, 65536, `4a7bfd1b8eb599d87883312df0bb48e0edd13034`, `dfd77f4e`, acceptable |
| `vmu.bios_japan` | Visual Memory ROM, Japan | optional | no | `jp1005-19991026-315-6208-04.bin`, 65536, `6cc2fbf4a67770988922117c300d006aa20899ac`, `6cab02c2`, ideal<br>`jp1005-19981209-315-6124-05.bin`, 65536, `fca1aceff8a2f8c6826f3a865f4d5ef88dfd9ed1`, `47623324`, acceptable<br>`jp1004-19980930-315-6208-01.bin`, 65536, `dc2fa2963138a1049a43f7f36439ad0a416ee8b4`, `8e0f867a`, acceptable<br>`jp1002-19980604-315-6124-03.bin`, 65536, `9ee7c87d7b033235e0b315a0b421e70deb547c7a`, `6c020d48`, acceptable<br>`jp1001-19980528-315-6124-02.bin`, 65536, `688b2e1ff8c60bde6e8b07a2d2695cdacc07bd0c`, `e6339f4a`, acceptable |

Not to be had freely: files of one's own go into `userdata/firmware/vmu/`.

## Casio Loopy (`loopy`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `loopy.bios` | Loopy processor ROM | optional | yes | `hd6437021.lsi302`, 32768, `17542ef275ea8ebeaaddd00d304232c3c355ea25`, `8c57ff9f`, ideal<br>`gloopy_bios.bin`, 32768, `6c4f7a3d5e1ca5f5d6bd41076c0de87dca4d4b7a`, `8a76d001`, acceptable |
| `loopy.sound` | Loopy sound ROM | optional | yes | `hn62434fa.lsi352`, 524288, `99f50be06b083fdb07e08f30b0b26d9037afc869`, `8f51fa17`, ideal<br>`gloopy_soundbank.bin`, 524288, `eb6d9f0fb14ec01ef2ec2f8b9a4bd5ad58911c37`, `a2393073`, acceptable |

Casio's two are taken before Gloopy's replacements when both are there. They go into `userdata/firmware/loopy/`.

## NEC PC-FX (`pcfx`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pcfx.bios` | PC-FX BIOS | **required** | no | `pcfxbios.bin`, 1048576, `1a77fd83e337f906aecab27a1604db064cf10074`, `76ffb97a`, ideal<br>`pcfxv101.bin`, 1048576, `8b662f7548078be52a871565e19511ccca28c5c8`, `236102c9`, ideal |

One of the two is needed. They go into `userdata/firmware/pcfx/`. MAME's set also has `fx-scsi.rom`, a SCSI card's, which isn't used.

## Sega Saturn (`saturn`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `saturn.bios` | Saturn BIOS, America and Europe | **required** | no | `mpr-17933.bin`, 524288, `faa8ea183a6d7bbe5d4e03bb1332519800d3fbc3`, `4afcf0fa`, ideal<br>`sega_100a.bin`, 524288, `3bb41feb82838ab9a35601ac666de5aacfd17a58`, `f90f0089`, ideal |
| `saturn.bios_jp` | Saturn BIOS, Japan | optional | no | `sega_101.bin`, 524288, `df94c5b4d47eb3cc404d88b33a8fda237eaf4720`, `224b752c`, ideal<br>`sega1003.bin`, 524288, `7b23b53d62de0f29a23e423d0fe751dfb469c2fa`, `b3c63c25`, ideal<br>`sega_100.bin`, 524288, `2b8cb4f87580683eb4d760e4ed210813d667f0a2`, `2aba43c2`, ideal |
| `saturn.bios_hisaturn` | HiSaturn BIOS | optional | no | `mpr-18100.bin`, 524288, `8a22710e09ce75f39625894366cafe503ed1942d`, `3408dbf4`, ideal<br>`hisaturn.bin`, 524288, `49d8493008fa715ca0c94d99817a5439d6f2c796`, `721e1b60`, ideal |
| `saturn.bios_vsaturn` | V-Saturn BIOS | optional | no | `vsaturn.bin`, 524288, `4154e11959f3d5639b11d7902b3a393a99fb5776`, `e4d61811`, ideal |

The American and European models use `saturn.bios`; each of the others needs its own. They go into `userdata/firmware/saturn/`.

## Funtech Super A'Can (`supracan`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `supracan.boot` | Super A'Can: the 68000's ROM, which tries the cartridge | **required** | no | `internal_68k.bin`, 4096, `a8e75633662978d0a885f16a4ed0f898f278a10a`, `8d575662`, ideal |
| `supracan.sound1` | Super A'Can: the first sound ROM | **required** | no | `internal_6502_1.bin`, 8192, `8bf17bf311afeb9974bee058ba63eef5e8b6f5c1`, `fc9fb05f`, ideal |
| `supracan.sound2` | Super A'Can: the second sound ROM | **required** | no | `internal_6502_2.bin`, 8192, `ab8f15506308b89d2f8ef01b88aa2595d4e1e779`, `bf950ab7`, ideal |
| `supracan.key` | Super A'Can: the ROM of the cartridges' UM6650. Without it a made-up one stands in. | optional | no | `umc6650.bin`, 16, `f94805457976d60b91e8df18f9f49cccec77be78`, `0ba78597`, ideal |

They go into `userdata/firmware/supracan/`.

## HP 150 (`hp150`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `hp150.d1` | HP 150 ROM 1818-3324 (E0000) | **required** | no | `HP 150 ROM 1818-3324 (E0000)`, 32768, `b956abc45b9aa82486fe0128dec7d29b8de81e47`, `500347b6`, ideal |
| `hp150.d2` | HP 150 ROM 1818-3437 (E8000) | **required** | no | `HP 150 ROM 1818-3437 (E8000)`, 32768, `aebab0fa62b1c5179c43f1260e720a43fe5b3f3e`, `a8064faa`, ideal |
| `hp150.d3` | HP 150 ROM 1818-3436 (F0000) | **required** | no | `HP 150 ROM 1818-3436 (F0000)`, 32768, `57ad5c2f27541d35c1843eca0fd6ef01f26debd9`, `48d2107e`, ideal |
| `hp150.d4` | HP 150 ROM 1818-3435 (F8000) | **required** | no | `HP 150 ROM 1818-3435 (F8000)`, 32768, `32e7c5aa3819fe95502fd9015a9e38f747a95f57`, `12bd88a9`, ideal |
| `hp150.d5` | HP 150 ROM 1818-3325 (B0000) | **required** | no | `HP 150 ROM 1818-3325 (B0000)`, 32768, `961203d8cad20abf451dc98f439162b430ff249f`, `ea4eb924`, ideal |
| `hp150.ii1` | HP 150 II ROM 1818-3952 (E0000) | optional | no | `HP 150 II ROM 1818-3952 (E0000)`, 32768, `0766f8171e8eb08793e2975b15db81573c3e227d`, `e4ba0da5`, ideal |
| `hp150.ii2` | HP 150 II ROM 1818-3953 (E8000) | optional | no | `HP 150 II ROM 1818-3953 (E8000)`, 32768, `9dc827fdb7b8e4f0bee2a15244113b598bf0fcd5`, `d8249adc`, ideal |
| `hp150.ii3` | HP 150 II ROM 1818-3954 (F0000) | optional | no | `HP 150 II ROM 1818-3954 (F0000)`, 32768, `694e044ecadd26149e0dee736d20a4ad8a084143`, `996d9bc9`, ideal |
| `hp150.ii4` | HP 150 II ROM 1818-3955 (F8000) | optional | no | `HP 150 II ROM 1818-3955 (F8000)`, 32768, `cc864bbbdddc8167425f54de6ba43377779331d2`, `db9c17a8`, ideal |
| `hp150.ii5` | HP 150 II ROM 1818-3951 (B0000) | optional | no | `HP 150 II ROM 1818-3951 (B0000)`, 32768, `de01d634cbce21e2d0611033606f8a8cddd31ece`, `9d09e4fd`, ideal |
| `hp150.characters` | HP 150 character ROM 1818-3328 | **required** | no | `HP 150 characters`, 16384, `75d0f282d5776486d9e33af9485611f76aab9f62`, `7f1c1d3e`, ideal |
| `hp150.settings` | HP 150 settings memory, as HP's defaults | optional | no | `HP 150 default settings`, 256, `08d59127d42324be257dd1c150e15425a3c8dba7`, `99be09da`, ideal |

## Philips P2000C (`p2000c`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `p2000c.rom` | P2000C start-up ROM (IPL 1.1) | **required** | no | `P2000CMainROM.BIN`, 4096, `49c0535ff1521a6f4008be8663833dd762047bda`, `a36302bd`, ideal |
| `p2000c.terminal` | P2000C terminal ROM | **required** | no | `P2000CTermROM.BIN`, 8192, `18599642410408291d74d5de83d2a2e762a85039`, `38c84f15`, ideal |
| `p2000c.font` | P2000C character ROM | **required** | no | `P2000CTermCharROM.BIN`, 4096, `77890f5a80c3fcc8b4268bdc56dc0e47efaf1f97`, `828196d3`, ideal |

## Piccoline (`rc759`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rc759.rom_2_51` | Piccoline: ROM 5.1, 512K board | **required** | no | `Piccoline: ROM 5.1, 512K board`, 32768, `23c4473c641606a56473791773270411d1019248`, `00a31948`, ideal |
| `rc759.rom_2_40` | Piccoline: ROM 4.0, 512K board | optional | no | `Piccoline: ROM 4.0, 512K board`, 32768, `f50afe5dfa1b33a36a665d32d57c8c41d6685005`, `d3cb752a`, ideal |
| `rc759.rom_1_51` | Piccoline: ROM 5.1, 256K board | optional | no | `Piccoline: ROM 5.1, 256K board`, 32768, `902dc5ce28efd26b4f9c631933e197c2c187a7f1`, `e1d53845`, ideal |
| `rc759.rom_1_21` | Piccoline: ROM 2.1, 256K board | optional | no | `Piccoline: ROM 2.1, 256K board`, 32768, `a8592d61d5e1f92651a6f5e41c4ba14c9b6cc39b`, `3a777d56`, ideal |

## Nintendo Game Boy Advance, SP and Micro (`gba`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `gba.bios` | Game Boy Advance BIOS | optional | yes | `gba_bios.bin`, 16384, `300c20df6731a33952ded8c436f7f186d25d3492`, `81977335`, ideal<br>`cult_of_gba_bios.bin`, 16384, `756f7e25a6204d224b3cd5212f4db60c85d05889`, `c76344e4`, acceptable |

## Sony PocketStation (SCPH-4000) (`pockstat`)

The unit's ROM of 16K. Version 061 is needed, version 110 only for the setting ROM.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pockstat.bios` | PocketStation ROM, version 061 | **required** | no | `kernel.bin`, 16384, `6ae880493ddde880827d1e9f08e9cb2c38f9f2ec`, `5fb47dd8`, ideal |
| `pockstat.bios_110` | PocketStation ROM, version 110 | optional | no | `J110-Vita.bin`, 16384, `b29a77bd9f91ce72582015ee6f6b6a740f1cc505`, `5b91d3e4`, acceptable |

## Bandai Pippin (`pippin`)

One ROM and the Cuda's program are needed; the other ROM versions are for the setting ROM. All are in MAME's set `pippin`, the Cuda's in `cuda`.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `pippin.rom13` | Pippin ROM 1.3 (September 1996) | **required** | no | `kinka13.rom`, 4194304, `8e512af6e34dd823f3defec77d43ecbff1ecad54`, `87a1337d`, ideal |
| `pippin.rom12` | Pippin ROM 1.2 (June 1996) | optional | no | `kinka12.rom`, 4194304, `3fa02e9b0fa702ac6e02edc08911eac8b50e2d1f`, `4fead4b3`, ideal |
| `pippin.romgm` | Pippin ROM Before release (January 1996) | optional | no | `kinka-pre.rom`, 4194304, `eb8739cab1807c6c7c51acc7f4a3afc1f9c6ddbb`, `4ff875e6`, ideal |
| `pippin.rom10.u4` | Pippin ROM 1.0, chip 341s0254.u4 | optional | no | `341s0254.u4`, 1048576, `7cbf5d6999e890f5e9ab2bc4b10ca897c4dc2016`, `3e2851ba`, ideal |
| `pippin.rom10.u3` | Pippin ROM 1.0, chip 341s0253.u3 | optional | no | `341s0253.u3`, 1048576, `d46ce4d87ca1120dfe2cf2ba01451f035992b6f6`, `d8ae5037`, ideal |
| `pippin.rom10.u2` | Pippin ROM 1.0, chip 341s0252.u2 | optional | no | `341s0252.u2`, 1048576, `e29c764816755662693b25f1fb3c24faef4e9470`, `3d584419`, ideal |
| `pippin.rom10.u1` | Pippin ROM 1.0, chip 341s0251.u1 | optional | no | `341s0251.u1`, 1048576, `2f63e215260a42fb7c5f2364682d5e8c0604646f`, `aaea2449`, ideal |
| `pippin.cuda` | Cuda's program, version 2.40 | **required** | no | `341s0060.bin`, 4352, `972b3778146d9787b18c3a9874d505cf606b3e15`, `0f5e7b4a`, ideal |

## RC2014 (`rc2014`)

The Pro, the default model, needs `24886009.bin`. The others belong to the other models or to the ROM setting.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `rc2014.r0000009` | RC2014 switchable ROM r0000009 (BASIC 32K ACIA + SCM 9), 64K | optional | no | `R0000009.BIN`, 65536, `40a030b931ebe6cca654ce056c228297f245b057`, `3fb1ced7`, ideal |
| `rc2014.r0000009plus` | RC2014 Plus ROM r0000009plus (128K) | optional | no | `R0000009Plus.BIN`, 131072, `3c4f9f984475095115e403f6431891ffd1d02ed1`, `88be9571`, ideal |
| `rc2014.00001000` | RC2014 pageable ROM 00001000 (CP/M Monitor ACIA) | optional | no | `00001000.BIN`, 65536, `e5f3b528e972f63cd243bd5057e7e7850436b671`, `e6509de9`, ideal |
| `rc2014.r0001000` | RC2014 switchable ROM r0001000 (BASIC 32K + CP/M Monitor ACIA) | optional | no | `R0001000.BIN`, 65536, `97c204ada65129ef61507faf74e29c8ec7a05064`, `5b174833`, ideal |
| `rc2014.r0001009` | RC2014 switchable ROM r0001009 (BASIC 32K + CP/M Monitor + SCM ACIA) | optional | no | `R0001009.BIN`, 65536, `0077ab5e669da6e95ed2f66c9e759067c4236e36`, `074a2d70`, ideal |
| `rc2014.k0001000` | RC2014 switchable ROM k0001000 (BASIC 56K + CP/M Monitor ACIA) | optional | no | `K0001000.BIN`, 65536, `c1213316746a6e2a7d2030b283f75c4f3a9c177a`, `619a9c3e`, ideal |
| `rc2014.k0000000` | RC2014 BASIC 56K ACIA (8K Intel HEX) | optional | no | `K0000000.hex`, 19725, `471ca07e1aea7bfc871ddbdf478a46f1dc779447`, `8b12dce2`, ideal |
| `rc2014.r0000000` | RC2014 BASIC 32K ACIA (8K Intel HEX) | optional | no | `R0000000.HEX`, 19725, `cb148755ed8de1cd96ed3242ceed4ed957264cec`, `5108395e`, ideal |
| `rc2014.24006000` | RC2014 pageable ROM 24006000 (BASIC + CP/M Monitor SIO/2) | optional | no | `24006000.BIN`, 65536, `ff5b3873abdcbe8ab48f62a9dbdf39314b938e89`, `3532872b`, ideal |
| `rc2014.24886009` | RC2014 pageable ROM 24886009 (BASIC + CP/M + SCM88 + SCM9, SIO/2) | **required** | no | `24886009.BIN`, 65536, `e9ac663cb85de4e3e041bce444712c00f46b6eb2`, `2731ca52`, ideal |
| `rc2014.r9.r90r9plus` | RC2014 Plus ROM r9.r90r9plus (128K) | optional | no | `R9.R90R9plus.bin`, 131072, `4a620f759a5b03b4cbc2c2599a204535ef5f260e`, `f19878e1`, ideal |
| `rc2014.r0881099` | RC2014 Mini II CP/M upgrade ROM r0881099 (SCM 88), 64K | optional | no | `R0881099.BIN`, 65536, `c96e9ebd6ce019c264aaea156532fcf807d4c74c`, `5619f399`, ideal |
| `rc2014.mini_ii_v1.2` | RC2014 Mini II ROM v1.2, 128K Intel HEX | optional | no | `Mini II v1.2.HEX`, 368687, `979352115a7a5e9b7465f8fca138cf378ebcce08`, `baf93487`, ideal |
| `rc2014.rc_1.512k` | RomWBW RC_Std 2.9.1-pre5 RC2014 kit ROM (Zed), 512K | optional | no | `RC_1.512k.rom`, 524288, `e9c0c79f873eecff9184836025c13915630274c5`, `f360d908`, ideal |
| `rc2014.rc_2.512k` | RomWBW RC_Std 2.9.1-pre5 with PPIDE, 512K | optional | no | `RC_2.512k.rom`, 524288, `34541851dc781033b00cdfbe445e1d91811da5c2`, `c3aefb4e`, ideal |
| `rc2014.rc_3.512k` | RomWBW RC_Std 2.9.1-pre5 with RTC, 512K | optional | no | `RC_3.512k.rom`, 524288, `2b78bb5ad0595b63c95dc58d48c5144320237362`, `749f7973`, ideal |
| `rc2014.rc_4.512k` | RomWBW RC_Std 2.9.1-pre5 with PPIDE and RTC, 512K | optional | no | `RC_4.512k.rom`, 524288, `ae0407f0a605e9b1262ce00acf393c30fd87d1e4`, `fbe44292`, ideal |
| `rc2014.rc_5.512k` | RomWBW RC_Std 2.9.1-pre5 with WDC Floppy, 512K | optional | no | `RC_5.512k.rom`, 524288, `57b21ce416a0a23e034c2efdb54f669f4b110878`, `4e1d00dd`, ideal |
| `rc2014.rc_6.512k` | RomWBW RC_Std 2.9.1-pre5 with WDC Floppy and PPIDE, 512K | optional | no | `RC_6.512k.rom`, 524288, `9121ca4246c520169cca47fda07143de8e903b3e`, `f2f1535e`, ideal |
| `rc2014.rc_7.512k` | RomWBW RC_Std 2.9.1-pre5 with WDC Floppy and RTC, 512K | optional | no | `RC_7.512k.rom`, 524288, `b9ee93215d69c185d5af511a1105ee06e6474ff2`, `57efe210`, ideal |
| `rc2014.rc_8.512k` | RomWBW RC_Std 2.9.1-pre5 with WDC Floppy, PPIDE and RTC, 512K | optional | no | `RC_8.512k.rom`, 524288, `6e740224276b9d0ae32bb28095c8a8ccb47c38b5`, `38cc2dfc`, ideal |
| `rc2014.rcz80_std_3_6_0` | RomWBW 3.6.0 RCZ80 standard, 512K | optional | no | `rcz80_std_3_6_0.rom`, 524288, `087b3094ab250946cacfb2af8ea146b670da39bd`, `87f2775f`, ideal |

## CERBERUS (`cerberus`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `cerberus.chardefs` | Character definitions for CAT's screen (chardefs.bin) | **required** | yes | `chardefs.bin`, 2048, `5e0080b2c721277d654be1028f9f82e7fa10fd1d`, `6a9e2820`, ideal |
| `cerberus.banner` | CAT's start-up picture (cerbicon.img) | **required** | yes | `cerbicon.img`, 874, `7bcc1457af3fd1aa53cc37d076bf5c1ae8a13c39`, `86cfc30d`, ideal |
| `cerberus.basicz80` | BBC BASIC for the Z80 (basicz80.bin): CAT's basicz80 and CHAIN of a .bbc program | optional | yes | `basicz80.bin`, 16891, `0e440877b1e87e8b4312ea5e96b0818f1b61a98c`, `3c30bbd8`, ideal |
| `cerberus.basic65` | The 6502 BASIC (basic65.bin): CAT's basic6502 and the .prg programs | optional | no | `basic65.bin`, 11670, `edf10c4bf6d0ca72783cb91d0cbf21e437db629b`, `92e73336`, ideal |
| `cerberus.capitan` | The character set the 6502 BASIC loads (capitan.fnt) | optional | yes | `capitan.fnt`, 2048, `51554f99f8a712b7c17099a1b4074e3d328927c6`, `7a91196d`, ideal |
| `cerberus.help` | The BIOS command list that help prints (help.txt) | optional | yes | `help.txt`, 586, `e01254a26d007dc3f7e571c61a054f4a8f33f774`, `27bb9737`, ideal |

## Nuova Elettronica Z80NE (`z80ne`)

The non-inverted dumps are wanted; files whose names end in `_cpl` are complemented and are not in the lists below.
The Z80NE needs the EP1390 (the default model Z80NETF's boot EPROM); the others belong to the other models or to the
Boot EPROM setting.

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `z80ne.ep1390` | EP1390 NE-DOS 1.5 boot EPROM (LX390, 1K) | **required** | no | `EP1390 NE-DOS 1.5 boot EPROM (LX390, 1K)`, 1024, `e23418b8f8261a17892f3a73ec09c72bb02e1d0b`, `dc2cbc1d`, ideal |
| `z80ne.ep382` | EP382 hex monitor (LX382 CPU card, 1K) | optional | no | `EP382 hex monitor (LX382 CPU card, 1K)`, 1024, `adcac04b83c09265517b7bafbc2f5f665d751bec`, `55818366`, ideal |
| `z80ne.ep390` | EP390 5.5K floppy BASIC boot EPROM (LX390, 1K) | optional | no | `EP390 5.5K floppy BASIC boot EPROM (LX390, 1K)`, 1024, `523caa97112a9e67cc078c1a70ceee94ec232093`, `e4dd7de9`, ideal |
| `z80ne.ep2390` | EP2390 NE-DOS G.1 boot EPROM (LX390, 1K) | optional | no | `EP2390 NE-DOS G.1 boot EPROM (LX390, 1K)`, 1024, `b80f75c1ac4905ae369ecbc9b9ce120cc85502ed`, `28d28eee`, ideal |
| `z80ne.ep683` | EP683 SONE boot EPROM (LX390, 2K) | optional | no | `EP683 SONE boot EPROM (LX390, 2K)`, 2048, `efd6412ecde67a2e8cd1141ff6d4cf7b8e9eca8c`, `1c586495`, ideal |
| `z80ne.ep548_1` | EP548 16K BASIC, chip 1 (548-1.ic1, 2K) | optional | no | `EP548 16K BASIC, chip 1 (548-1.ic1, 2K)`, 2048, `0ea8af010786a080f823a879a4211f5712d260da`, `868cad39`, ideal |
| `z80ne.ep548_2` | EP548 16K BASIC, chip 2 (548-2.ic2, 2K) | optional | no | `EP548 16K BASIC, chip 2 (548-2.ic2, 2K)`, 2048, `ccf31d3f9d02c3b68a0ee3be4984424df0e83ab0`, `ac297d99`, ideal |
| `z80ne.ep548_3` | EP548 16K BASIC, chip 3 (548-3.ic3, 2K) | optional | no | `EP548 16K BASIC, chip 3 (548-3.ic3, 2K)`, 2048, `ff5b6e49a137c2ff9cb760c39bfd85ce4b52bb7d`, `9c1fe511`, ideal |
| `z80ne.ep548_4` | EP548 16K BASIC, chip 4 (548-4.ic4, 2K) | optional | no | `EP548 16K BASIC, chip 4 (548-4.ic4, 2K)`, 2048, `0beaa8927faaf61f6c3fc0ea1d3d5670f901aae3`, `cb5e0de3`, ideal |
| `z80ne.ep548_5` | EP548 16K BASIC, chip 5 (548-5.ic5, 2K) | optional | no | `EP548 16K BASIC, chip 5 (548-5.ic5, 2K)`, 2048, `e736a3124819ffb43e96a8114cd188f18d538053`, `0bd4559c`, ideal |
| `z80ne.ep548_6` | EP548 16K BASIC, chip 6 (548-6.ic6, 2K) | optional | no | `EP548 16K BASIC, chip 6 (548-6.ic6, 2K)`, 2048, `57588be4e360658dbb313946d7a608e36c1fdd68`, `6d663034`, ideal |
| `z80ne.ep548_7` | EP548 16K BASIC, chip 7 (548-7.ic7, 2K) | optional | no | `EP548 16K BASIC, chip 7 (548-7.ic7, 2K)`, 2048, `d52f1519c798e91f25648e996b1db174d90ce0f5`, `0bab06c0`, ideal |
| `z80ne.ep548_8` | EP548 16K BASIC, chip 8 (548-8.ic8, 2K) | optional | no | `EP548 16K BASIC, chip 8 (548-8.ic8, 2K)`, 2048, `2de7a8941ba48d463974c73d62e994d3cbe2868d`, `f381b594`, ideal |
| `z80ne.ep529` | EP529 character generator, characters 00-7F (LX529, 2K) | optional | no | `EP529 character generator, characters 00-7F (LX529, 2K)`, 2048, `06412336458fd5687675a2d5a470ce4b14acbf0c`, `85a63f89`, ideal<br>`EP529 version 2 (patched, LX529, 2K)`, 2048, `3ab3b899b4d434db3afff851da1da91d5b7f724b`, `5cf894b4`, acceptable |
| `z80ne.ep530` | EP530 character generator, characters 80-FF (LX529, 2K) | optional | no | `EP530 character generator, characters 80-FF (LX529, 2K)`, 2048, `b52d5574852042b88af775fddc070977ec6fb6e2`, `2de246c5`, ideal<br>`EP530 version 2 (patched, LX529, 2K)`, 2048, `88ea422c356964c315d429e3901df813c1593d2a`, `5ecdb818`, acceptable |

## Interton VC 4000 and its relatives (`vc4000`)

| Firmware | What it is | Needed | Shipped | Known dumps (file, size, SHA-1, CRC32, status) |
|---|---|---|---|---|
| `vc4000.hobby` | Hobby Module's monitor | optional | no | `HobbyModule.bin`, 2048, `43956f8e2a8e59238ed7a50e98aef0c7646730d9`, `8a33c6cc`, ideal |
