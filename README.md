# P4U2 Improvement Mod

An unofficial mod for the Steam version of **Persona 4 Arena Ultimax**, inspired by the
[BBCF Improvement Mod](https://github.com/libreofficecalc/BBCF-Improvement-Mod). It is a single `d3d9.dll` placed in the
game folder. It draws extra information and menus on top of the game.

[日本語の説明](README.ja.md) · [What the mod does to your PC, and how to check it](SECURITY.md)

> **Please read this first**
> - **This mod was written with AI (Claude).** It has not had an independent security review. The full source is here so
>   that you can check it or build it yourself. [SECURITY.md](SECURITY.md) lists what it reads, writes and sends, and
>   where to look in the code.
> - It is a **beta**. Some features have not been tested in the real game yet (see [Status](#status)).
> - The game's license agreement (EULA) forbids modifying the game. This mod is not approved by ATLUS, SEGA or
>   Arc System Works, and there is no official guarantee that playing online with a mod installed is allowed.
>   Use it at your own risk.

## Features

| Feature | Where it works |
|---|---|
| Hitboxes, frame meter, frame advantage, damage and combo scaling (with each character's combo rate, Shadow type and Awakening) | Training, replays, offline versus |
| Show or hide each kind of hitbox and each side (1P, 2P), and change the outline width and fill | Training, replays, offline versus |
| Change character, color, Persona, glasses, stage and music without leaving the mode | Training |
| Start training straight from the title screen or main menu, with the characters, stage, music and side (1P or 2P) you pick | Title screen, main menu, training character select |
| Dummy actions on wake-up, after blocking and after being hit, including sweeps, throws, Furious Action and Bursts | Training |
| Practice input delay: delay your own inputs by 1 to 6 frames to get used to online play | Training |
| Pause and frame step, save states (4), saving and editing dummy recordings | Training (pause and frame step also in replays) |
| Rewind a replay and take control from any point | Offline replays |
| Skip the versus screen with a button | Offline modes and replays |
| Skip the versus screen automatically, when both players have the mod and turned this on | Two-player Player Match rooms (off by default) |
| Input delay from 0 to 6 frames instead of the game's fixed 3, when both players have the mod and picked a value | Two-player Player Match rooms (game default at first) |
| "Rematch?" on the results screen: if both say yes, the mod goes through the room and character select for you | Two-player Player Match rooms (off by default) |
| Choose the character-specific values in online training (Junpei's score, Teddie's items and so on), when both players have the mod and turned this on | Two-player Player Match rooms (off by default) |
| See who in the room has the same mod (they can also see that you have it) | Player Match rooms |
| A short notice when someone joins the room during your match, with their name and ping | Player Match |
| Jukebox: change the music, or add your own files | Offline modes and menus; "Match music" for online matches |
| Custom palettes: edit colors in-game, export and load `.p4pl` files. Cut-ins (supers, Awakening, Instant Kill) use the same colors | Offline modes and online matches |
| Log in to the network automatically after the game starts | Main menu (off by default) |
| Enter ranked with a setup you chose (character, color, navigator, search conditions), at startup or from a menu. Change the setup and enter again without character select | Main menu and ranked menu (automatic entry off by default) |
| History of your online grade, network color and PSR, plus ping and rollback | Online and menus |

Hitboxes, frame data and the training tools are **turned off online**. Online, the mod changes the colors you see and the
music you hear. Four more things work only in Player Match rooms with just two people, and only if both players turned
them on: the versus screen skip, the input delay, rematches and the character values in online training. None of them work in
ranked matches.

Auto login and ranked entry only operate the menus for you. They do nothing during a match, and changing your setup stops
being possible once an opponent is found.

With an opponent who has the same mod, it also exchanges colors and the chosen in-game song. You can turn that off
(`TAB` > "Sharing"). In Player Match rooms, it sends a tiny "I have this mod" message to everyone in the room, so that people
with the mod can see each other. You can turn that off too (`TAB` > "Mod users").

The menus are available in English, Japanese, Simplified Chinese, Korean, Portuguese and Spanish.

## Install

1. Close the game. Download the zip from **Releases** and extract all of it.
2. Run `install.bat`. It finds the game folder and copies `d3d9.dll` into it.
   You can also do it by hand: put `d3d9.dll` next to `P4U2.exe`.
3. Start the game. If an info panel appears at the top left, it works. Press `TAB` for the tools.

**Updates:** when the game starts, the mod looks up the newest version on GitHub, tells you in the main menu if there is one, and
can open the release page in your browser. It never downloads or replaces files: install the new version by hand, as above.
(v18 to v24 could update from inside the game. That was removed in v25 for security.) You can turn the check off with
`TAB` > "Update" > "Check at startup".

To remove it, run `uninstall.bat` or delete `d3d9.dll`. No original game file is changed.

The full list of keys and options is in [release/README_en.txt](release/README_en.txt).

**Antivirus:** AVG quarantined an earlier build (v14) as `IDP.Generic`. Other antivirus software may also react to an
unsigned DLL that hooks into a game. If you are not sure about the file, don't add an exception for it. Check the
source and build it yourself instead.

## Build it yourself

You need Windows and **Visual Studio 2022** (or its Build Tools) with "Desktop development with C++". There are no
third-party libraries and nothing is downloaded during the build.

```bat
build.bat
```

This builds the mod, runs the tests, and leaves the result in `build-x64\Release\d3d9.dll`. Copy that file next to
`P4U2.exe`.

To make the release zips, run `powershell -ExecutionPolicy Bypass -File tools\package.ps1` afterwards. They appear in
`dist`.

## Palettes

- Put `.p4pl` files in `p4u2im_palettes\<character>\` inside the game folder, then pick one with `TAB` > Color > "Palette".
- Cut-ins are painted while a match loads. If you change colors during a match, they follow the next time a match loads.
- To make one, change the colors on the same screen and choose "Export". You get one file you can share.
- A `.p4pl` file is always 8,344 bytes: a short header, a name, a creator, a note, and eight tables of 256 colors
  (character, Persona and six effects). The exact layout is at the top of
  [src/core/palette_file.hpp](src/core/palette_file.hpp).
- Raw `.hpl` palettes from the game work too: `name_00.hpl` is the character, `_01` the Persona, `_02` to `_07` the effects.
- BBCF `.cfpl` files can't be used, because the characters and the color layout are different.

## Status

The core logic is covered by automated tests that run against fake game memory (`tests/test_core.cpp`). That does not
prove that everything works in the real game. These parts still need testing there:

- Showing who in the room has the same mod
- Sharing colors that were added by replacing game files
- Taking over from an automatic rematch with Cancel
- Choosing character values in online training, beyond the few sessions tried so far
- Your opponent's shared colors on their cut-ins in online matches (offline cut-ins have been tested)
- Exchanging songs between two players
- Starting training from the title screen or main menu as 2P (starting as 1P has been tested)
- Input delay on slow connections, and settings other than 0 and 1 frame
- Drawing on 16:10 monitors: tested only with generated pictures (21:9 has been confirmed)

Hitboxes on Persona attacks were compared with the pictures in the game for Yu and Yosuke, facing both ways. Other characters
use the same calculation but have not been compared one by one.

Sharing colors, the versus screen skip, rematches and an input delay of 0 and 1 frame have worked in real matches, but only
in a few so far.

The addresses are for Steam build ID 9549348. On any other version the mod shows a message and turns itself off.

Bug reports are very welcome. Please include `p4u2im.log` from the game folder.

## Source layout

| Path | Contents |
|---|---|
| `src/core/` | Logic that does not depend on Windows: safety gate, hitboxes, frame data, dummy, palettes, sharing format, update check |
| `src/win/` | The `d3d9.dll` proxy, hooks, drawing, input, music, Steam messages, version check |
| `tests/` | Automated tests |
| `tools/` | Packaging script, preview tools, and a read-only script used to find addresses |
| `release/` | The installer scripts and the readme files that go in the zip |
| `DESIGN.md`, `DETAILS.ja.md` | Design notes and a detailed feature description (both in Japanese) |

Most comments in the code are in Japanese.

## License

[MIT](LICENSE). This covers the code in this repository only. Persona 4 Arena Ultimax and everything in it belong to
their respective owners. No game files are included here.
