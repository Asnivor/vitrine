<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Command line

`vitrine-cli` does everything without a window.

## Machines and games

```
vitrine-cli list-cores                              # the machines and all their settings
vitrine-cli run --game "Elite.dsk" --frames 3000    # find the game's machine and run it
vitrine-cli run --core bbcmicro --sync model=Master128 --frames 600
vitrine-cli firmware --core c64                     # what it needs, and what was found
```

## Video

```
vitrine-cli play game.vtm --dump game.mkv                       # a movie, as the machine drew it
vitrine-cli play game.vtm --film monitor4k --dump game.mkv      # filmed on its monitor
```

## Disks and tapes

```
vitrine-cli media identify mystery.img
vitrine-cli media list game.d64
vitrine-cli media extract game.dsk --to files/
vitrine-cli media convert game.adf game.hfe
vitrine-cli disk-info game.dsk
```

## Music

```
vitrine-cli jukebox rip game.tzx music.ay
vitrine-cli jukebox render music.ay --dump out.flac
```

Without arguments it lists all of its commands. It ends with 0 when all went well, 1 when a check failed, 2 for a mistake in the command and 3 for an error.
