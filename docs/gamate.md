<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Bit Corporation Gamate (`gamate`)

**Status:** works. All 61 cards of the local set start and play. The link between two machines is open.

The Gamate (1990) was Bit Corporation's rival to the Game Boy, with its games on cards the size of a credit card. UMC bought
it and sold it on. There is one model, and a setting chooses between the two versions of its BIOS.

## Sources

Kevin Horton took machines of both makes apart and wrote down what he measured: "Gamate Inside", V1.00, 29 June 2016
(`blog.kevtris.org`). The core follows it. MAME's driver was written from the same notes and differs from them in a few points,
where the notes are followed:

- The processor is an NCR 65CX02, a plain 6502. It is no 65C02: those instructions are missing.
- The timer's interrupt stays until the processor fetches the interrupt vector. MAME holds it for a moment only.
- 5A00h always reads 3 in its low two bits. MAME has a latch there that a read of 5800h sets.
- Addresses where nothing answers read as their own high byte.
- Y scroll values of C8h and above: D0h to D7h, E0h to E7h and F0h to F7h keep eight lines less the low three bits still at
  the top. The rest act as 0.

## The machine

One chip runs from a 4.433 MHz crystal. The processor has half of that, the sound chip a quarter.

| Address | |
|---|---|
| 0000-1FFF | 1K of RAM, eight times |
| 2000-3FFF | the connector's peripheral select; nothing was made for it |
| 4000-43FF | the AY-3-8910: the register is the address's low four bits. Write only |
| 4400-47FF | read: the buttons, a pressed one reads 0 (Up, Down, Left, Right, A, B, Start, Select). Write: the byte to send |
| 4800-4BFF | the byte received |
| 4C00-4FFF | an access sends a bit |
| 5000-53FF | the display's registers |
| 5400-57FF | the connector's bus, FFh |
| 5A00-5AFF | 5Bh |
| 6000-DFFF | the card |
| E000-FFFF | the 4K BIOS, twice |

**Picture** (`src/devices/video/gamate_video`). 160 by 150 dots, 72,900 clocks a frame, 60.81 a second. Vitrine draws each
line when the chip sends it. The picture makes no interrupt.

**Sound.** `devices::Ay3891x`, with channel A on the left, B on the right and C on both.

**Timer.** An interrupt every 32,768 clocks of the crystal, 135.28 a second.

**The card** has a chip that keeps its ROM shut. The BIOS sends "BIT CORPORATION" to it, bit 2 of 135 writes to 6000h, and
reads bit 1 eight times: 47h, the first bit first. Then the ROM is there. Whether the chip compares what it was sent isn't
known; here any write will do. Cards up to 32K have no banks. On bigger ones a write from C000h chooses the 16K at A000h, and
the 16K at 6000h is the first. On the 4-in-1 card a write at 8000h to 9FFFh chooses that too; it is known by its SHA-1.

After that the BIOS looks for "COPYRIGHT BIT CORPORATION" at 6005h and adds up 7000h to 7FFFh. If either is wrong, or
without a card, it stops with an empty screen.

## Settings and firmware

`bios`: `umc` (ICASC00002, 1990) or `bit` (ICASC00001, 1994). The BIOS is needed and isn't shipped: `gamate_bios_umc.bin` and
`gamate_bios_bit.bin`, 4K each. With one of the two there, the machine starts with it whatever the setting says.

## Controls

Arrows, `Z` (A), `X` (B), Backspace (Select), Return (Start), and the same on a gamepad with its stick.

## Tests

`[gamate_video]` and `[gamate]` (our own ROM and card; three real cards where they are present). The test ROM is in
`tests/roms/gamate`: it stands in for the BIOS and has a card of its own.

## Every card tried

Run with Start pressed at intervals, and the pictures looked at (28 December 2026). *World Cup Soccer*'s menu lacks its
digits and *Insect War*'s title is ragged: both are so on the real machine, says Horton.

| Folder | MAME description | Size | Board | What it does |
|---|---|---|---|---|
| 1milwhys | One Million Whys | 512K | banked | menu (slow: 1500) |
| 4in1 | 4-in-1 (Mini Golf, Cube-Up, Brick Blaster, and Vindicators) | 128K | 4in1 | menu |
| baoqingt | Bao Qing Tian | 512K | banked | title picture |
| baseball | Baseball | 64K | banked | team select |
| basketba | Basketball | 256K | banked | player select |
| bomblast | Bomb Blaster | 32K | plain | title, then maze play (slow: play by 1200) |
| boom | Boom | 32K | plain | READY screen |
| boxforum | Box Forum | 32K | plain | continue/change level menu |
| brikblst | Brick Blaster | 32K | plain | playfield |
| cosmicfg | Cosmic Fighter | 32K | plain | playfield |
| cubeup | Cube Up | 16K | plain | title, then stage/music menu |
| dinoball | Dino Ball | 32K | plain | title |
| dinobibo | Dino Bibo | 32K | plain | playfield |
| dinopark | Dinosaur Park | 512K | banked | title picture |
| dknight | Legend of Dragon Knight | 64K | banked | title |
| dvcastle | Devil Castle | 32K | plain | title |
| encbrick | Enchanted Bricks | 32K | plain | title/menu |
| famous7 | Famous 7 | 64K | banked | title (1500), play (3000) |
| fanttrav | Fantasy Travel | 128K | banked | title |
| fistofth | Fist of Thunder | 64K | banked | playfield |
| flgoblin | Flying Goblin | 64K | banked | title |
| flipuzle | Flipuzzle | 32K | plain | playfield |
| fortress | Fortress of Fierceness | 32K | plain | playfield (slow: by 1500) |
| ftnnluck | Fortune 'n Luck | 128K | banked | wheel/playfield |
| galaxinv | Galaxy Invaders | 32K | plain | playfield |
| goldpyra | The Golden Pyramid | 512K | banked | title |
| gprace | GP Race | 128K | banked | menu |
| hannibal | Further Adventures of Hannibal The Cat | 512K | banked | map/playfield |
| hothero | Hot Hero | 512K | banked | playfield |
| incouple | Incantational Couple | 32K | plain | playfield |
| insectwa | Insect War | 512K | banked | title |
| jewelris | Jewelriss | 32K | plain | title |
| kikiinla | Kiki Inland | 64K | banked | playfield |
| killshot | Kill Shot | 32K | plain | playfield |
| kungfu | Kung-Fu Fighter | 32K | plain | playfield |
| marauder | Marauder | 32K | plain | playfield |
| marsvoya | Mars Voyage | 64K | banked | playfield |
| mightbox | Mighty Boxer | 128K | banked | title, play by 3000 (slow) |
| mightytk | Mighty Tank | 32K | plain | playfield (slow: by 3000) |
| minigolf | Mini Golf | 32K | plain | playfield |
| mjigsaw | Magic Jigsaw | 32K | plain | playfield |
| moneymaz | Money Maze | 32K | plain | playfield |
| monstpit | Monster Pitfall | 32K | plain | playfield |
| mythasam | Myth of Asamia | 32K | plain | title |
| pharaoh | Pharaoh Revenger | 32K | plain | playfield |
| pipemani | Pipemania | 32K | plain | playfield |
| punkboy | Punk Boy | 64K | banked | playfield |
| quizfigh | QuizFighter | 256K | banked | title/playfield (slow: by 1500) |
| robinhoo | Robin Hood | 512K | banked | title |
| rotat | Riddle of the Ancient Tomb | 512K | banked | playfield |
| santa | Nightmare of Santa Claus | 32K | plain | playfield |
| snowman | Snowman Legend | 32K | plain | playfield |
| tennis | Tennis | 32K | plain | playfield |
| timewarr | Time Warrior | 32K | plain | playfield |
| tornado | Tornado | 32K | plain | READY, then play (slow: 1500) |
| toughguy | Tough Guy | 128K | banked | playfield |
| treashnt | Treasure Hunter | 32K | plain | playfield |
| vindicat | Vindicators | 32K | plain | playfield |
| volpanic | Volcano Panic | 128K | banked | intro/title |
| wcupsocc | World Cup Soccer | 64K | banked | playfield |
| wittyape | Witty Apee | 32K | plain | menu |

## Open items

- The link between two machines. Nothing is received, and what is sent goes nowhere.
- The colours are MAME's, by eye from films of the machine. The glass is as slow as the Mega Duck's (a dot
  goes half of its way in a picture), by eye; "Slow LCD" turns that off.
- Whether the card's chip compares the text.
