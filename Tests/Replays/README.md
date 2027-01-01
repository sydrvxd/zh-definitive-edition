# Reference values for regression.ps1

`matches.txt` holds the matches of `Tests/Lan/regression.ps1`: map, computer players (grade, side, team), seed, number of logic frames and the checksum of every 600th frame. The checksum covers everything that has to be the same on all computers. There is nothing of the original game in it. The lines with `recorded` belong to `definitive/rec-*.rep`: two persons played these matches (option `orders` of the self test), and their orders are calculated again.

```
pwsh Tests/Lan/regression.ps1                     # all, about one minute, the exit code is the number of problems
pwsh Tests/Lan/regression.ps1 -Only rec-*         # some of them
pwsh Tests/Lan/regression.ps1 -Only defcon6 -Accept   # take over new values, only after a change of the rules that was intended
```

The first number in `matches.txt` (`rules`) is the checksum of the ini files. If it differs, the original game is another version, and all values are different for that reason alone. The scripts of the computer players (`SkirmishScripts.scb`) come from the original game as well.

`-Accept` hides every fault that is in the program at that moment. Before, find out for at least one match which object changes first and why.

## Find the first difference

A match that differs is played again with the old and with the new program. The arguments are in the first lines of `games.ps1` (`Get-MatchArgs`), the options in `LanSelfTest.cpp`.

1. Option `log1` writes the checksum of every frame. It is calculated every 10 frames, with `everyframe` in every one. The first line that differs is the frame in question.
2. Option `dumpat<frame>` writes all objects with place, health, state and an own checksum, the checksum of every player and the number of the last group into a file beside the log, and the last places in the code that took a random value. Compare the two files with `diff`: the first line that differs is the object, or the random value that one of the two did not take.
3. If the same program gives different values from time to time, the cause is not the change: look for unset values, the clock, the frame rate, or a setting. Settings are in the line `OPTIONS` of the log. "Strike back" (`Retaliation`) is an order of the player and rightly changes a match.
4. Is it one of the unset values? `build.ps1 -Fill` builds a program with a pattern in all of them. Option `before<frames>` plays another match in the same program first, to find what is left over from it.

# Check 60 Hz replay determinism

`linux_60hz_tournament_desert.rep` records a 739-tick Zero Hour skirmish on Tournament Desert. It was recorded on Linux x86-64 with the `GX60Z4` replay signature. At frame 89 the player orders a construction dozer to move. The recording uses Zero Hour 1.04 assets with INI checksum `0xDDF31B10` and map checksum `0x15F63DEA`.

Launch either Zero Hour build from a working game installation. On Windows, place the executable alongside the game assets before running it. Pass the absolute path to the fixture.

```sh
./Definitive -headless -replay /path/to/Tests/Replays/linux_60hz_tournament_desert.rep
```

A successful run exits with code 0 and reports `Game Time: 00:12/00:12`. The first printed checksum comparison is frame 200. Strict playback checks later frames as well and returns a failure on a mismatch. An independent Windows x86 recording of the same match produced the same four checksums.

| Simulation frame | Recorded CRC |
| ---: | --- |
| 0 | `0xC195E560` |
| 200 | `0x1234D3AD` |
| 400 | `0x1797E71F` |
| 600 | `0xFB6882AC` |

## Check rate changes in one process

The Windows 30 Hz recording of the same dozer order is included as
`windows_30hz_tournament_desert.rep`. From a Zero Hour installation with the
retail assets, run the three recordings sequentially in one process.

```sh
./Definitive -headless \
  -replay /path/to/Tests/Replays/windows_30hz_tournament_desert.rep \
  -replay /path/to/Tests/Replays/linux_60hz_tournament_desert.rep \
  -replay /path/to/Tests/Replays/windows_30hz_tournament_desert.rep
```

Expect exit code 0, seven verified comparisons at 30 Hz, three at 60 Hz, then
seven at 30 Hz. The 30 Hz recording first compares frame 100 (`0x720B3D1D`).
Both CMake configurations should produce the same results.
