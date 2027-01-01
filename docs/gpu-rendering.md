# Drawing on the graphics card

**Status:** agreed 2027-01-01 (section 9). Nothing of it is built yet.

It has two purposes. Some machines draw more than a processor can keep up with: the Nintendo 64 is the first, and the Dreamcast and
the PSP come after it. And many people like to play 3D games in a larger, sharper picture than the machine had, also on machines that are fast enough
without a card, such as the PlayStation. A longplay keeps the original picture, which stays the standard. This is a plan for one layer by which any core can draw on the graphics card, on Windows, Linux and macOS, built for the N64
first. Every such core can draw without it as well.

## 1. In short

- **One layer, on SDL's GPU API**, which the front end has already. It runs on Direct3D 12, Vulkan and Metal, so a Mac needs no
  Vulkan. Cores see a small interface of our own, never SDL.
- **Compute shaders with whole numbers**, not the card's own triangles. The card then gives exactly what the software gives, on
  every make of card, and movies and states stay the same whichever draws.
- **The software renderer stays the reference.** It is tested against the card picture by picture, and takes over when there is
  no card, or when the card fails in the middle of a game.
- **The N64's renderer is ours**, in HLSL, after the method of paraLLEl-RDP (MIT). To take paraLLEl-RDP itself is the way out if a
  trial shows that SDL's API is not enough (stage 1).
- **Larger pictures** (2x, 4x) come from the same shaders, for the eye only. They never reach the machine's memory.

## 2. What it has to do

1. Movies, states and rewind give the same with the card as without it, and on any other card.
2. Windows, Linux and macOS, and cards of NVIDIA, AMD, Intel and Apple, old laptops included as far as SDL goes.
3. Without a window too: `vitrine-cli`, video dumps and tests.
4. Any core may use it. What the cores have in common is written once.
5. Rewind stays cheap, though it needs the machine's memory many times a second.

## 3. What was looked at

| Way | For | Against |
|---|---|---|
| **SDL_GPU** | In the program already, with its shaders' build; one shader source for the three systems; the picture is on the presenter's device without a copy; also works without a window (Re-shoot does it) | Only what the three systems share: no specialisation constants, no importing of our memory, no 8- or 16-bit buffers to count on, 8 read and 8 written buffers a shader |
| **Vulkan directly** | paraLLEl-RDP could be taken whole: proven on N64 games, with larger pictures | On a Mac only through MoltenVK or KosmicKrisp (Apple silicon and macOS 26); a second graphics API beside the front end's, and pictures handed from one to the other; about 36,000 lines that aren't ours (10,000 for the RDP, 26,000 of Vulkan helpers, as ares has them); each later core would be written in raw Vulkan |
| **OpenGL** | Old cards | Apple stopped at 4.1, which has no compute shaders |
| **WebGPU** (Dawn, wgpu) | The three systems | A large dependency for the same limits as SDL's |
| **A layer of our own** over Direct3D, Vulkan and Metal | Everything allowed | Three back ends to keep alive, which is SDL's work done again |

What SDL asks for: Vulkan 1.0 with a few common extensions, Direct3D 12 at feature level 11_0 on Windows 10, Metal on Apple silicon or an
Intel Mac of the Mac2 family. Cards below that use the software renderer.

### The limits, and what they mean for the N64

- **No 8- or 16-bit buffers.** HLSL has no 8-bit buffers, and SDL checks only for shader model 6.0, which has no 16-bit ones. paraLLEl-RDP needs
  both, because two neighbouring pixels share a 32-bit word of RDRAM. Ours draws into buffers with a word for each pixel
  (colour, depth, the ninth bits), and a last step puts them back into bytes by a mask of what was written.
  SDL can ask Vulkan for more features, but that helps on Vulkan alone.
- **No specialisation constants.** paraLLEl-RDP makes a shader for each state of the RDP while the game runs, and uses one that can do all
  until it is ready. We build a few variants beforehand (copy and fill, one cycle, two cycles, with and without depth) and read the
  rest of the state from a buffer. That is slower for the card. How much is what the trial must show; paraLLEl-RDP's author measured
  2,000 to 5,000 pictures a second on middling cards of 2020, so there is room to lose some.
- **No importing of our memory.** paraLLEl-RDP lets the card read the emulated RDRAM where it lies. We send and fetch ranges
  (section 5). That also leaves out the one extension that gave it trouble between drivers.
- **No times from the card.** Measure by waiting for a fence, and with the makers' own tools.

## 4. Exact, or for the eye

There are two ways for a core to use the card, and a core says which:

- **Exact.** What is drawn goes back into the machine's memory, so it is part of the emulation. Whole-number arithmetic only, equal
  bit for bit to the software renderer. The N64 is this.
- **For the eye.** A larger or finer picture beside the exact one. It is never read by the machine, isn't in the state and may differ
  from card to card.

The card's own triangles and texture units can't be exact: their rounding, their edges and their filters differ between makers. So can
the results of floating-point division. In compute shaders whole numbers are the same everywhere.

Who draws is therefore a **Setting** and not a SyncSetting: a movie made with the card plays back without it.

## 5. How the N64 uses it

The RDP's front (`devices/video/n64_rdp/processor.h`) hands complete commands to a renderer: `bind`, `submit`, `finish`. The card's renderer is
a second class with the same three, chosen where the machine is made, so the software's path costs nothing more.

1. **Gather.** `submit` only writes the command down, with the state it is drawn in. Nothing waits.
2. **Textures travel with their command.** The RDP loads textures through 4 KB of TMEM, so the bytes of a load are
   copied from RDRAM when the command is given. The game may change them straight afterwards, as it may with the software. Where the source is
   something the card has drawn itself and not yet given back, the card takes its own copy.
3. **Send** at a Full Sync, when the list is long, or when something has to be known.
4. **Draw**, in compute passes: set up the triangles, sort them into tiles of 8x8, then for each pixel in the order of the commands: coverage,
   texture, combiner, depth, blender.
5. **Give back.** The ranges drawn are copied out behind the drawing and taken over when needed.

**When the result is needed.** Each 4 KB page of RDRAM that the card will write is marked when its command is gathered. The
core waits for the card ("settles") when:

- the processor or a DMA touches a marked page. The VR4300 has a data cache, so this is looked up at a cache miss and at an uncached
  access, and not at every load;
- the VI shows a marked page. Games mostly show what was drawn a picture or two ago, which will be ready by then;
- a state is made, for a slot or for rewind.

All of these are decided by the emulation and not by how fast the card is, which is the rule for threads too
(`common/ordered_worker.h`). The DP's interrupt comes at the emulated time and waits for nothing.

**The VI** stays in software at first: it reads the finished picture from RDRAM. It goes to the card with the larger pictures.

**If the card fails** (a driver restarts, a laptop changes cards), the commands since the last settling are still there, and RDRAM on our side is as it
was then. The software draws them, a notice says so, and the game goes on.

**The RSP** stays on the processor, with the recompiler in time. Once the card draws, the RSP and the VR4300 decide the speed.

### Why not only a thread

The Saturn's sprites have a thread of their own, and the N64's software renderer can have one in the same way, by the same
commands and the same settling. **That part is worth doing first**: it needs no card, every computer gains, and the card's renderer then
fits in its place. It also gives the figure that is still missing: how fast the software is. The N64 core has no speed figures yet.

## 6. The layer

```
src/gpu/            what a core sees: no SDL in it
  device.h          Device: buffers, programs, batches, settle
  kit/              shader parts for every core: tile sorting, edge walking, putting pixels back into bytes
  sdl/              the implementation on SDL_GPU, used by the GUI and by vitrine-cli
shaders/gpu/        *.comp.hlsl, built by shadercross as the others are
```

A core is given a `gpu::Device*` in `CoreCreateParams`, and `nullptr` means software. Calls are for whole batches, so they can be virtual. About this much:

```cpp
class Device {
public:
  virtual Buffer buffer(std::size_t bytes, Use use) = 0;
  virtual Program program(std::string_view name) = 0;           // "n64_rdp/shade_two_cycles"
  virtual void write(Buffer to, std::size_t at, std::span<const std::byte> data) = 0;
  virtual void run(Program, std::span<const Buffer> reads, std::span<const Buffer> writes, std::span<const std::byte> constants, Groups) = 0;
  virtual void fetch(Buffer from, std::size_t at, std::size_t bytes) = 0;
  virtual Batch send() = 0;
  virtual bool settle(Batch, std::span<std::byte> into) = 0;    // false: the card has failed
};
```

- **Buffers and programs are made when the core is**, not during a frame. The rule against allocation in `run_frame` gets an exception for
  what SDL and the driver do inside `send`.
- **Threads.** A command buffer of SDL's belongs to the thread that asked for it. The core's are made, filled and sent on the emulation
  thread, the presenter's on the window's. They share a device, so a larger picture is shown without leaving the card.
- **`VideoView`** gets a texture beside `pixels` for such a picture. `pixels` is always there, so screenshots, tests and dumps go on
  working; a dump of the larger picture fetches it.
- **`host::Session`** stays without graphics: it only passes the device on.
- **The setting** is the same for every such core: *Drawing: automatic, graphics card, software*. Automatic takes the card where there is a real one.

## 7. The cores after the N64

| Machine | What draws | Through this layer |
|---|---|---|
| **Dreamcast** (and Naomi) | PowerVR2: floating-point vertices, tiles of 32x32, and it sorts see-through surfaces at each pixel by itself | The tile sorting of the kit, and a list for each pixel. This is awkward with a card's own triangles and natural in compute. Its pictures seldom go back to the processor |
| **PSP** | GE: transforms vertices itself, 16-bit depth, 2 MB of its own memory | As above, with a step for the vertices. Games do read its memory back, which the pages of section 5 are for |
| **PlayStation** | Whole numbers, 1 MB of memory | Fast enough in software. Larger pictures, for the eye. The first after the N64: simple polygons, and a software renderer to compare with, so it shows early whether the layer serves more than one console |
| **Saturn** | Two video chips, whole numbers | Larger pictures of the VDP1's polygons. Harder: the VDP2 mixes them with its own planes, line by line |
| **3DO, Jaguar** | Stretched pictures; a processor that games program themselves | Larger pictures of the 3DO's, perhaps. Little to win on the Jaguar |

### Larger pictures

- A **Setting** of each such core, *3D picture size: original, 2x, 4x*, the original at the start. It changes nothing in movies, states or timing.
- The machine's own picture is always drawn too, and it alone is what the machine can read.
- Flat parts (text, backgrounds, sprites) stay as they were drawn, made larger in whole steps.
- A video dump takes the original unless the user asks for the larger one.
- The PlayStation's corners stand on whole dots, so its polygons tremble, and a larger picture shows it more. Corners kept more finely than the
  machine did, for the larger picture only, would be a setting of their own.

**Floating point** is the open question for the first two. The plan is to turn vertices into fixed point on the processor, by rules of our own
that are the same on every computer, and draw with whole numbers from there, dividing by tables. If that can't come close enough
to the machine, the way back is: the card draws for the eye, and where a game reads the picture back, software draws that part
exactly. To be tried before the Dreamcast is begun, not now.

So the kit is written with the N64 and with these in mind: the tile sorting takes a tile size and a count of layers, and knows nothing of the RDP.

## 8. Stages

Each ends with something that can be measured, and the work can stop after any.

0. **The N64's software renderer on its own thread**, with the marked pages and the settling. Tests compare it with the plain one.
   Measure games on a fast and on a slow computer.
1. **A trial of the layer**, thrown away afterwards if it fails: `gpu::Device` on SDL, and the RDP's hardest path (two cycles, filtered textures,
   depth and blending) as compute shaders. **Go on** if it gives the software's exact bits on Direct3D 12, Vulkan and Metal, and
   draws a heavy scene in less than 4 ms on a laptop's built-in graphics, the way there and back included. **Otherwise** take
   paraLLEl-RDP with Vulkan, behind the same commands and the same settling.
2. **All of the RDP**, until every test agrees.
3. **The setting, the failing card, `vitrine-cli`**, notes for users, and the host needs on the N64's page.
4. **Larger pictures**, with the VI on the card. The N64's first release has all up to here.
5. **The PlayStation's larger pictures**, then the Saturn's if they turn out well.
6. **Before the Dreamcast:** the trial with fixed-point vertices and sorted layers.

### Tests

- **Against our software renderer:** random commands in every mode, the public RDP tests, and lists of commands recorded from real games (local,
  as the games are). Every byte of RDRAM and every ninth bit must agree.
- **A check while playing** (a developer's option): both draw, and the first command that differs is named.
- **On GitHub's machines**, which have no cards: Mesa's software Vulkan on Linux, and perhaps what the macOS machines offer. SDL takes
  the first Direct3D adapter it is offered, so whether Windows' own software one can be used there has to be tried.
- **By hand**, on real cards, before each release: a program in `vitrine-cli` that runs the comparison and says what card it was.

### What may go wrong

| Risk | What is done about it |
|---|---|
| One large shader is too slow on built-in graphics, or takes a driver very long to build | It is the first thing that stage 1 measures; more variants made beforehand, or stage 1's way out |
| A compiler for one of the systems gets something wrong | The comparison runs on all three from the first day |
| Waiting for the card costs more than it saves, in games that read the picture back | Count the settlings in each game. Automatic can choose software for one that settles too often |
| Rewind waits for the card each time it keeps a state | The ranges drawn are fetched anyway. If it still costs too much, keep states at the moments when nothing is outstanding |
| The Mac can't build HLSL for Metal | As now: the Metal shaders are made on Windows and checked in |

## 9. What the maintainer decided (2027-01-01)

1. **One layer for all consoles**, on SDL's API. No core brings a graphics API of its own. What is good in paraLLEl-RDP goes into it, as below.
2. **Larger pictures come with the N64's first release.**
3. **Automatic is the standard setting**: the card draws where there is one. It is switched on when the comparison with the software agrees on all
   three systems, not before.
4. **The N64's software renderer may have a thread of its own.**

### paraLLEl-RDP inside the layer

Its licence (MIT) lets us take as much as we like, with its notice kept. In this order:

- **Its shaders' arithmetic and its sorting into tiles**, rewritten in HLSL for the layer's limits (section 3). That is most of what makes it
  exact and fast, and the tile sorting goes into the kit, for the later consoles.
- **Its way to larger pictures**: a copy of RDRAM for each part of a pixel, drawn by the same arithmetic.
- **Its tests' random commands**, compared with our own software renderer. The renderer that it compares with itself (Angrylion's) isn't used.
- **The whole of it, with Vulkan, as a second renderer** behind the same commands and the same settling: only if the trial of stage 1 fails. It would
  be for the N64 alone, and the layer would still be built for the others.

## Sources

Read on 2027-01-01: SDL's `SDL_gpu.h` and its three back ends (release 3.4); paraLLEl-RDP's README and source (commit 1cecd042, MIT) and the Vulkan
helpers that ares ships with it (commit e4500a55); ares's release notes for version 130, which brought paraLLEl-RDP to macOS by MoltenVK; Khronos and
Mesa on KosmicKrisp. The speed of paraLLEl-RDP is its author's figure; nothing was measured here.
