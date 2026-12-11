# The command line

    openbgi [OPTIONS] [GAME [the game's own arguments]]

GAME is a game's folder, a `.zip` or `.iso` of one, or any file in the
game's folder; on macOS, Linux and Haiku also such a folder or archive
on another computer, as `ssh://host/path` ([below](#a-game-on-another-computer)).
Without GAME, OpenBGI plays the game in the current folder, or shows the
launcher when there is none.

On Windows, use `openbgi.com` in a console to see the output.

## Playing

| Option | Meaning |
|---|---|
| `--overlay` | Play a folder without writing into it; saves go to your data folder |
| `--unpack-cache=MB` | Keep up to MB megabytes of unpacked archive files, so that a file loaded again is not unpacked again. Without it: a 64th of the machine's memory, and no more than an 8th of what is free, between 32 and 512. `--unpack-cache=0` keeps none, as version 1.0 |
| `--threads=N` | Paint the picture on N threads. Without it: one for each processor. `--threads=1` is the way of version 1.0 |
| `--simd=NAME` | The fast drawing loops to use: `none`, `sse2`, `neon` or `avx2`. Without it: the fastest your processor has (also `BGI_SIMD`) |
| `--patch=FILE` | Lay a zip archive or a folder of files over the game; may be repeated, a later one wins |
| `--lang=en` / `--lang=ja` | Language of OpenBGI's own messages (also `BGI_LANG`) |
| `--no-disc-check` | Treat the game as registered; skips the disc check of older games |
| `--disc-marker` | Let the game see the marker file of a disc copy (the original's behaviour: the game then refuses to run from a disc copy) |
| `--movies=decoder` / `--movies=player` | Movies by the built-in decoder, or by the system's player first (Windows) |
| `--dialogs=frame` / `--dialogs=host` | Message boxes drawn inside the game's picture, or as system windows |
| `--child-windows=frame` | Child windows drawn inside the game's picture (the default on Windows, Linux and macOS) |
| `--child-windows=host` | Child windows as windows of their own, where the system has them (Windows, Linux). They do not follow the desktop's scale or a resized window |
| `--stand-in-font=gothic` / `mincho` / `auto` | Which built-in font replaces a font that is not installed |
| `--own-pad-keys=on` / `off` | Use or ignore the pad keys a game sets itself |

## A game on another computer

GAME, and the file of `--patch=`, can be a path on a computer you reach
with `ssh`: a game's folder, a `.zip` or an `.iso`.

    openbgi ssh://me@nas.local/home/me/games/Tayutama
    openbgi ssh://nas.local:2222/~/games/Tayutama.zip
    openbgi "ssh://nas.local/games/My%20Game"

The form is `ssh://[user@]host[:port]/path` (`sftp://` is the same). The
path begins with `/`; `/~/` is the user's home folder on that computer
(`ssh://host/~/games`). A space or other odd character is written `%20`,
`%23` ... or the whole address is put in quotes.

- The game is only read: it is played like a folder that cannot be
  written to, and what it writes goes to your data folder
  ([files.md](files.md)). Nothing is written to the other computer.
- OpenBGI starts your own `ssh` program (`ssh -s host sftp`) when such a
  path is used, and never otherwise. The other computer needs an SFTP
  server, which an ordinary `sshd` has. Your keys, your agent,
  `~/.ssh/config` and `known_hosts` are used as they are, so a host that
  `ssh host` reaches is reached by OpenBGI. A password or a question about
  a new host is asked on the terminal OpenBGI was started from; started
  from an icon, there is none, so use a key or the agent.
- The folders are listed once at the start and the files are read as the
  game asks for them, a few blocks at a time. Over a slow connection copy
  the game first (`rsync -a host:/path/game/ ~/games/game/`).
- If the connection is lost, OpenBGI starts it again once; a connection
  that cannot be made is not tried again until the next start.
- The launcher does not list such games; start them from the command
  line. The Windows program and the browser's do not take these paths.

## Compatibility

OpenBGI detects which engine version a game needs. These override it.

| Option | Meaning |
|---|---|
| `--engine=NAME` | Use this engine profile (`--list-engines` prints the names) |
| `--productname=NAME` | The product name the game's scripts ask for |
| `--games=FILE` | Use this `openbgi.json` |
| `--enable=FAMILY:OP`, `--disable=FAMILY:OP` | Switch a single instruction on or off |

## The launcher

| Option | Meaning |
|---|---|
| `--launcher=dialog` | Ask for the game with the system's folder dialog instead |
| `--preview=none` | Do not make title pictures of games that were never played |

## Information

| Option | Prints |
|---|---|
| `--version` | The version |
| `--help` | The options |
| `--detect` | How the game is identified |
| `--list-engines` | The engine profiles |
| `--list-missing` | The instructions of the game's profile that OpenBGI does not implement |
| `--list=ARCHIVE` | The entries of an `.arc` archive |
| `--extract=ARCHIVE` | Writes an archive's entries into a folder (`--out=DIR`, `--entry=NAME`, `--raw`, `--convert`) |
| `--debug`, `--debug=pause` | Opens the debugger with the game |

## Tools

`openbgi COMMAND` runs one of the modding tools: `dump`, `pack`, `scn`,
`asm`, `bpc`. `openbgi help COMMAND` prints a command's arguments. They
are described in the modding documents of the source repository
(`docs/modding/`).

A game folder named like a command is given as `./NAME`.

## The game's own arguments

Arguments after GAME go to the game as they would to the original
program, for example `"Do not use mutex."` to run a second copy from
the same folder.

## Environment

| Variable | Meaning |
|---|---|
| `BGI_SSH` | The program to start for an `ssh://` path in place of `ssh`; it gets the same arguments |
| `BGI_LANG` | `en` or `ja`, as `--lang=` |
| `BGI_GAMES` | An `openbgi.json` to use, as `--games=` |
| `BGI_ENGINE` | An engine profile, as `--engine=` |
| `BGI_DATA` | Another place for `games/` ([files.md](files.md)) |
| `BGI_DPI` | The desktop's scale in dots per inch, when OpenBGI reads it wrongly: `96` is 100 %, `144` is 150 %, `192` is 200 %. On Windows also `off`: OpenBGI leaves the scaling to Windows, which enlarges the whole window as a picture |
| `BGI_GL` | Linux and Windows: `off` never shows the picture through OpenGL (the processor scales it, and Windows switches the display's mode for full screen); `force` uses OpenGL even when software draws it; `old` also takes the path of OpenGL 3.0 on a newer one, for trying it |
| `BGI_FONT_GOTHIC`, `BGI_FONT_MINCHO`, `BGI_FONT` | A font file to use for the games' Gothic or Mincho text (Linux, macOS, Haiku) |
