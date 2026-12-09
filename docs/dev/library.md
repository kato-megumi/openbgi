# A surveyed game library

A Windows share of games (mapped `Y:\Game`), surveyed on 2026-11-25:
what is there, which Ethornell build each game carries, and what the
port's detector says about it. 34 games, engine builds 1.614.1 to 1.687.

How it was measured:

- A game directory is one that holds `sysprg.arc`. A full-depth scan of
  the share found 34; none hides deeper than two levels.
- The engine build is the executable's own version string
  (`Version : x.xxx - Compatibility : 1.72`). Every game in the library
  declares compatibility 1.72.
- "Linked" is the PE link timestamp of the executable.
- The product name, the program hash and the suggested profile come from
  `openbgi --detect` on a copy of `system.arc` + `sysprg.arc`. The exe is
  never read for these: a game is identified by its programs alone
  ([versions.md](versions.md), "Detecting the game").
- "(lacks N)" after a profile: no build has every opcode and argument
  form the programs use; N is what the closest one lacks. Without it the
  profile's whole range covers the programs.
- Why the closest build can lack one at all:
  [conflicts.md](conflicts.md).
- The suggested profiles were re-measured on 2026-11-26, after the
  1.643 and 1.644 profiles were added from a vendor audit
  ([conflicts.md](conflicts.md)). The first measurement (2026-11-25)
  lacked those two builds; every 2017-2019 suggestion in the table moved.
- Measured a third time on 2026-11-27, after the 1.651, 1.665,
  1.668, 1.678 and 1.685 profiles were added from a second vendor
  audit and the `0x7F` dispatcher was dated 1.665
  ([conflicts.md](conflicts.md)). The table below is that third
  measurement; the 2026-11-26 moves above are history.

The survey needed the disassembler fix of commit `d65d482`: before it,
`--detect` crashed on every build newer than 1.663 (branch targets read
past the label map).

## The library

Sorted by link date. "known game": the games table (`version.c`) holds
the product name or hash, so detection is exact, not a suggestion.

| Linked | Directory | Executable | Engine | Product name | Programs | Suggested profile |
|---|---|---|---|---|---|---|
| 2015-08-28 | サクラノ詩 | BGI.exe | 1.614.1 | Sakuranouta | 84f4b5d2fc3440c3 | 1.616 |
| 2016-03-17 | Fureraba HD Renewal Edition | fureraba.exe | 1.622 | FriendToLoverHD | 5509f54e52d5be1f | 1.599 |
| 2016-03-17 | フレラバ HD Renewal Edition | フレラバ.exe | 1.622 | FriendToLoverHD | 91c98d24fc91bc10 | 1.599 |
| 2016-09-01 | 千の刃濤、桃花染の皇姫 | BGI.exe | 1.636.1 | SenNoHatouTsukisomeNoKouki | known game | 1.636 |
| 2017-07-04 | Wonderful Everyday | BGI.exe | 1.643.1 | SubarashikihibiENG | f62bf813ce3c85d6 | 1.643 |
| 2017-10-27 | MakingLovers | MakingLovers.exe | 1.644.1 | MakingLovers | b4edc24b4b5be6f1 | 1.643 |
| 2018-01-25 | 縁りて此の葉は紅に | Yorikure.exe | 1.645 | YoriteKonohaWaKurenaiNi | ff3498e0c7c29f1e | 1.651 |
| 2018-03-23 | MakingLoversFDvol1 | MakingLovers_FD01.exe | 1.647 | MakingLoversFD01 | f087109487fd8037 | 1.643 |
| 2018-03-23 | MakingLoversFDvol2 | MakingLovers_FD02.exe | 1.647 | MakingLoversFD02 | a35d90f4901a636b | 1.643 |
| 2018-03-23 | Making＊Lovers After Stories | MakingLovers_FD.exe | 1.647 | MakingLoversFD01 | ca2e785f7e5e0298 | 1.643 |
| 2018-12-21 | Sugar Style | SugarStyle.exe | 1.651.9 | SugarStyle | 8fc466dbd63fa651 | 1.651 |
| 2018-12-21 | SugarStyle_jpn | SugarStyle.exe | 1.651.9 | SugarStyle | 7ac435f61a33d4e5 | 1.651 |
| 2019-09-02 | 千の刃濤、桃花染の皇姫 -花あかり- | BGI.exe | 1.654.1 | SenNoHatouTsukisomeNoKoukiFD | 676857eacb6aff21 | 1.636 |
| 2019-11-01 | どっちのｉが好きですか？ | Isuki.exe | 1.654.3 | DottinoIgaSukidesuka | 5af4585b1d9d80b2 | 1.651 (lacks 1) |
| 2020-01-21 | あまいろショコラータ | amachoco.exe | 1.655.2 | AmairoChocolate | e3897ca41a77ec76 | 1.653 (lacks 1)† |
| 2020-02-06 | HaremKingdom | HaremKingdom.exe | 1.656.3 | HaremKingdom | 7cd695db13ed3f5f | 1.659 (lacks 1) |
| 2020-08-17 | さくらの雲＊スカアレットの恋 | saclet.exe | 1.658.5 | Saclet | b09a9affe662bf06 | 1.653 |
| 2020-11-04 | まどひ白きの神隠し | madokino.exe | 1.659.2 | MadoiShirokinoKamikakushi | known game | 1.659 (lacks 1) |
| 2020-11-24 | 素晴らしき日々10th | BGI.exe | 1.659.2 | Subarashikihibi10th | c4d618f112187b2e | 1.651 |
| 2021-03-26 | ゆびさきコネクション | ゆびさきコネクション.exe | 1.659.7 | YubisakiConnection | e5006ac7b55b3005 | 1.659 |
| 2021-04-14 | あまいろショコラータ2 | amachoco2.exe | 1.659.8 | AmairoChocolate2 | 688fbbdfd00d9e07 | 1.653 (lacks 1) |
| 2021-04-22 | MakingLovers フルHDリマスター | MakingLovers.exe | 1.659.8 | MakingLoversFullHD | 054ba93cdd11042c | 1.659 |
| 2021-08-30 | 思い出抱えてアイにコイ!! | 思い出抱えてアイにコイ!!.exe | 1.662 | OmoideKakaeteAiniKoi | 0dd562b548a0edee | 1.659 |
| 2022-05-30 | ジュエリー・ハーツ・アカデミア | jeweha.exe | 1.665 | JewelryHeartsAcademia | 8c5f0ad6511bad8f | 1.685 |
| 2022-08-19 | アルカナ・アルケミア | arcana.exe | 1.667 | ArcanaAlchemia | known game | 1.667 |
| 2023-04-17 | 恋にはあまえが必要です | 恋にはあまえが必要です.exe | 1.668.4 | KoinihaAmaegaHitsuyoudesu | ab791e98f1c01cb5 | 1.685 |
| 2023-10-23 | あまいろショコラータ３ | amachoco3.exe | 1.678 | — | a98ef45a9227b27f | 1.685 (lacks 2) |
| 2024-12-04 | ヤっても出られない部屋に閉じ込められたので引き続きもっとヤる話 | (same name).exe | 1.684 | — | 4e0e68fa8026aa0b | 1.685 (lacks 3) |
| 2024-12-16 | ジュエリー・ナイツ・アルカディア ‐The ends of the world‐ | jewena.exe | 1.684 | — | 84af2bce5bb89592 | 1.685 (lacks 2) |
| 2025-03-25 | 蒼の彼方のフォーリズム ULTIMATE EDITION_DL版 | (same name).exe | 1.685.3 | — | 81c783cd0dfc252b | 1.685 (lacks 1) |
| 2025-03-25 | 蒼の彼方のフォーリズムEXTRA1 ULTIMATE EDITION_DL版 | (same name).exe | 1.685.3 | — | e38eb550b2bb962c | 1.685 (lacks 1) |
| 2025-03-25 | 蒼の彼方のフォーリズムEXTRA2 ULTIMATE EDITION_DL版 | (same name).exe | 1.685.3 | — | 02ddd9195c44ed11 | 1.685 (lacks 1) |
| 2025-05-19 | ハッピーウィークエンド | ハッピーウィークエンド.exe | 1.686.2 | — | d7a9a2e293f1aab5 | 1.685 (lacks 3) |
| 2026-03-31 | トリプルペアリング -Triple Pairing- | トリプルペアリング.exe | 1.687 | — | b4b30b69867bdd31 | 1.685 (lacks 1) |

† The port's reference game for the amachoco profile work. It runs under
`--engine=1.669`, pinned by the vendor census
([../amachoco/](../amachoco/)); the heuristic's 1.653 is a neighbouring
build, one opcode short: `91 F6`, a dead fragment in the scripts
([conflicts.md](conflicts.md)).

### What the survey says

- Eight games carry builds newer than 1.669: 1.678, two 1.684,
  three 1.685.3, 1.686.2 and 1.687. Since 2026-11-29 the eleven
  games of the zone are hash-pinned in the games table at the opset
  their staged exes carry - 1.678 for dirs 13, 17, 24 (the 1.684
  pair carries that opset), 1.685 for dirs 20, 21, 32-34 (the
  1.686.2 and 1.687 exes) - and the two over-age x86 games and dir
  28 with their own builds below.

- From 1.678 on, the boot programs carry no product-name check (the
  "80 E8" comparison of [program_file.md](program_file.md)): detection
  of those games falls to the program hash and the opcode heuristic
  alone. Their product names above come from the exe or the directory.
- Two games over-age: ジュエリー・ハーツ・アカデミア (1.665) and
  恋にはあまえが必要です (1.668.4) first suggested 1.685, but the
  2026-11-29 pins keep them on their own builds: main `12` is
  AddFp from its 1.665 birth, so their compact heads are served, and
  the slots their flows reach that are born 1.665+ stay unported
  (dir 18 halts on main `18`; see the dynamic check below).
- Two pairs are the same build in two editions: Fureraba / フレラバ
  (1.622, 2016-03-17) and Sugar Style / SugarStyle_jpn (1.651.9,
  2018-12-21). The exes are the same build; the program sets differ
  (different hashes, one English, one Japanese).
- Making＊Lovers After Stories declares the product name of FD vol 1:
  its boot program descends from that of the fan disc.
- 千の刃濤、桃花染の皇姫 is the full game; the games table's entry holds
  the trial's hash. The product name still matches, so detection is
  exact.
- Of the 31 games the table did not know, eleven (the 1.685 zone and
  dir 28) entered `kDefaultGames` on 2026-11-29, hash-pinned. The
  remaining 20 (their hashes are in the table above) are the data
  needed to extend it further; not done here.

## The opcodes the port still lacks, per game

Measured 2026-11-28 with a new aid: `BGI_DETECT_OPS=1 openbgi
--detect DIR` prints the instruction set of the programs, one
`use <family> 0x<opcode>` line per opcode the flow analysis finds
(`Detect_Explain`, `src/core/detect.c`). Each game's set was crossed
with `openbgi --engine=PROFILE --list-missing` at the suggested
profile. What remains is what the programs use and the port would
answer with its "not implemented yet" error.

Re-measured later the same day, after opcodes `77` and `44` landed and
with every family line of the `--list-missing` output crossed in: the
first pass had missed every Sys0/Sys1/Grp1/Grp2 blocker below — its
main-family and Ext0/Ext1 counts match this pass, but its per-game
lists and the 1.685-zone counts were short. All tables are this
final state.

Cleared 2026-11-29: the 111-op wave gave the ten games' unions their
handlers, and `--engine=1.678 --list-missing` as well as
`--engine=1.685 --list-missing` answer 0. The blocker counts of the
ten below are the pre-wave state; the scan rerun after the main-12
birth fix is the dynamic check at the end of this file.

Handler gaps only: opcodes the programs use that no build serves
(the decode artifacts named above) stay outside this measure.

### The 24 games of the profiles before 1.678

Zero blockers: the re-port wave of 2026-11-28 landed the last
seventeen ops of the old ranking (`81 2C 2D 39 E0`, `80 26`,
`91 0A`, `91 BB`, `C0 06`, `92 1B 94 95 F6`, `op 5D`, `op 64`,
`81 B8`, `B0 8C`, and `op 56` for dir 10) in `src/vm/ops_*.c`,
after opcode `77` (which had stood in every one of the 24) and
`op 44` (eight of them) landed the same week. Every opcode the
programs of all twenty-four use is served at the game's profile.
The programs still decode completely but one flow of dir 03 - a
decode artifact, not a missing handler.

| Dir | Game | Profile |
|---|---|---|
| 01 | Fureraba HD Renewal Edition | 1.599 |
| 02 | HaremKingdom | 1.659 |
| 03 | Making＊Lovers After Stories | 1.643 |
| 04 | MakingLovers | 1.643 |
| 05 | MakingLovers フルHDリマスター | 1.659 |
| 06 | MakingLoversFDvol1 | 1.643 |
| 07 | MakingLoversFDvol2 | 1.643 |
| 08 | Sugar Style | 1.651 |
| 09 | SugarStyle_jpn | 1.651 |
| 10 | Wonderful Everyday | 1.643 |
| 11 | あまいろショコラータ | 1.669 (pinned) |
| 12 | あまいろショコラータ2 | 1.653 |
| 14 | アルカナ・アルケミア | 1.667 |
| 15 | サクラノ詩 | 1.616 |
| 16 | さくらの雲＊スカアレットの恋 | 1.653 |
| 19 | どっちのｉが好きですか？ | 1.651 |
| 22 | フレラバ HD Renewal Edition | 1.599 |
| 23 | まどひ白きの神隠し | 1.659 |
| 25 | ゆびさきコネクション | 1.659 |
| 26 | 千の刃濤、桃花染の皇姫 | 1.636 |
| 27 | 千の刃濤、桃花染の皇姫 -花あかり- | 1.636 |
| 28 | 思い出抱えてアイにコイ!! | 1.662 (pinned) |
| 30 | 素晴らしき日々10th | 1.651 |
| 31 | 縁りて此の葉は紅に | 1.651 |

### The ten games that suggest 1.685

The eight builds after 1.669 plus the two over-age x86 games (18,
29), all eleven hash-pinned now (their pinned profiles in the first
table above). The lists below were measured at the profile then
suggested - the ten all at 1.685 - before the pins. Their programs
do not decode completely - 435 to 1507 flows per game stay
undecoded - so these lists are lower bounds:

| Dir | Game | Programs | Used | Undecoded | Blockers |
|---|---|---|---|---|---|
| 13 | あまいろショコラータ３ | 113 | 241 | 835 | 29 |
| 17 | ジュエリー・ナイツ・アルカディア ‐The ends of the world‐ | 113 | 212 | 766 | 27 |
| 18 | ジュエリー・ハーツ・アカデミア -We will wing wonder world- | 112 | 521 | 1464 | 27 |
| 20 | トリプルペアリング -Triple Pairing- | 126 | 167 | 662 | 24 |
| 21 | ハッピーウィークエンド | 124 | 212 | 698 | 28 |
| 24 | ヤっても出られない部屋に閉じ込められたので引き続きもっとヤる話 | 124 | 210 | 689 | 28 |
| 29 | 恋にはあまえが必要です | 122 | 502 | 1507 | 28 |
| 32 | 蒼の彼方のフォーリズム ULTIMATE EDITION_DL版 | 88 | 166 | 435 | 24 |
| 33 | 蒼の彼方のフォーリズムEXTRA1 ULTIMATE EDITION_DL版 | 88 | 164 | 436 | 24 |
| 34 | 蒼の彼方のフォーリズムEXTRA2 ULTIMATE EDITION_DL版 | 88 | 164 | 436 | 24 |

Nineteen opcodes appear in all ten: main `03 0D 0E 0F 12 13 18 19
1B 1C 1D 1E 1F 2C 2E 3B 3C 3E 47`. The 2026-11-28 wave cleared the
shared tier, `op 58 5D 5F 64 7C` among them; the 2026-11-29 wave
gave every 1.678 and 1.685 birth of the union below a handler, and
the vendor-empty slots keep their stubs (parity). Nothing of the
union is answered with "not implemented yet" any more. The union
over the ten games:

```
main: 03 0D 0E 0F 12 13 18 19 1A 1B 1C 1D 1E 1F 2C 2D 2E 2F 36 37
      3B 3C 3E 3F 46 47 73
81:   01 06
91:   F8 F9 FA
92:   0F
B0:   12
```

The E0 family shows up only in this zone: the wave registered its
nine 1.669 slots (`00 40 80 90 92 94 96 C0 C2`), and no E0 opcode
remains in the union.

Regenerate: `BGI_DETECT_OPS=1 bin/linux/openbgi-x86_64 --detect
tmp/ydetect/NN` crossed with `openbgi --engine=PROFILE
--list-missing` - the staged arcs of the survey are the input; no
game install is read.

A dynamic check the same day agrees with the tables: a headless boot run
(`openbgi-headless-x86_64 --engine=PROFILE` over the staged arcs) raises
no opcode error in any of the twenty-four pre-1.678 games - every halt is
the staging itself (a missing sysgrp/sound arc, no BGI.gdb: "invalid
sound-effect number", "invalid frame rate [ 0 ]", "file does not
exist"), and the runs of dirs 01 and 22 stay error-free until cut.

Re-run 2026-11-29, after the main-12 birth fix: `12` is `AddFp` from
its 1.665 birth (jeweha 1.665, table `0x52D660`, slot `12` reads
`0x00481C00`; arcana 1.667 and koiniha 1.668 carry the same thunk;
amachoco 1.655 and omoide 1.662 leave the slot empty) and `13` is
born at 1.678 - there was never a renumber. The ten now run past
`12` and raise no "not implemented" any more: dir 17 stays
error-free until cut; dir 28 halts on its staging alone (the invalid
sound-effect number; one picture presented); dir 18 advances past
`12` and stops on main `18`, a born-1.665 slot still unported - the
expected next blocker. The rest halt inside the run window on
"Undefined base instruction": dir 13 on `$94`, dir 24 on `$3E`,
dir 20 on `$DC`, dir 21 on `$B1`, dirs 32/33/34 on `$B5`, dir 29 on
`$F2`. Every one of those slots reads empty in the vendor tables
measured (koiniha 1.668, the build dir 29 profiles: all six 0;
aokana 1.685, two editions, the builds dirs 32-34 profile:
`$94 $B1 $B5 $DC` all 0; `$3E` is born 1.685 and `$94` is filled in
no build measured), so the original never executes them at boot: the
port's path reaches code the original does not. Whether that is an
operand-size desync of the 1.665-1.685 compact block or a flow the
original gates is the next decode wave. An intermediate rerun had
read these eight as halt-free; the registration rows at 1.678/1.685
are the same before and after the fix, so that reading stands
unexplained.
The staged arcs are enough for boot-level scans; deeper scenes need the full
game directories (`Y:\Game`, reachable from WSL through powershell.exe).

## The games the port knows that are not in the library

The games table (`version.c`) lists 39 game editions. Fourteen are in
the library above (SenNoHatou, MadoiShirokinoKamikakushi,
ArcanaAlchemia, and the eleven hash-pinned on 2026-11-29). The other
25:

| Game | Engine build | Profile |
|---|---|---|
| NurseryRhyme (trial) | 1.58/389.2 | 1.58 |
| NurseryRhyme | 1.64/398.3 | 1.64 |
| Itsusora (ItsukaTodokuAnoSorani) | 1.66/428.6 | 1.66 |
| Fortune Arterial | 1.69/438.1 | 1.69/444 |
| Tayutama (trial; the reference of this reimplementation) | 1.69/444.2 | 1.69/444 |
| Tayutama (retail) | 1.69/451.3 | 1.69/451 |
| Tayutama HD | 1.69/472.2 | 1.69/472 |
| Kira Kira Curtain Call (English edition) | 1.492.1 | 1.492 |
| PrismRhythm | 1.494 | 1.494 |
| DiamicDays | 1.529.2 | 1.529 |
| Gackoh | 1.535.1 | 1.535 |
| Gackoh HD | 1.547 | 1.547 |
| HanairoHeptagram | 1.553.3 | 1.553 |
| MagicalCharming! | 1.573.2 | 1.573 |
| SekaiToSekaiNoMannakaDe | 1.588.3 | 1.588 |
| UnmeisenjouNoPhi | 1.599 | 1.599 |
| KodomoNoAsobi | 1.616.3 | 1.616 |
| Tayutama2AS | 1.640.10 | 1.640 |
| WakabaironoQuartet | 1.653.3 | 1.653 |
| NekoTsukuSakura | 1.654.3 | 1.654 |
| Yoake mae yori Ruri iro na (Win10) | 1.658.2 | 1.659 |
| Yoake mae yori Ruri iro na (PS2, Win10) | 1.658.2 | 1.659 |
| Yoake mae yori Ruri iro na (Moonlight Cradle, Win10) | 1.658.2 | 1.659 |
| Yumahorome | 1.662.1 | 1.662 |
| HarukaAonoHanayomeni | 1.669.1 | 1.669 |

Link dates and compilers of these: [versions.md](versions.md).
