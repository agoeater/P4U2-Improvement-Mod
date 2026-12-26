# What this mod does to your PC

[日本語](SECURITY.ja.md)

This mod was written with AI (Claude) and has not had an independent security review. This page describes what the code
does, and points to the files where you can check each statement. If you find something that doesn't match, please open
an issue.

## Short version

- It runs inside the game's own process, as a `d3d9.dll` that the game loads. It doesn't open or change other processes.
- The only network traffic it creates is small messages to your current opponent, through Steam. It has no code for
  web requests, sockets, updates, telemetry or downloads.
- It writes files only in the game folder, and all of them start with `p4u2im`.
- The DLL doesn't touch the registry.
- It uses no third-party libraries.

## Network

Code: [src/win/steam_net.cpp](src/win/steam_net.cpp) (sending and receiving), [src/core/share.cpp](src/core/share.cpp)
(format and checks), [src/core/controller_share.cpp](src/core/controller_share.cpp) (when it runs).

- Uses Steam's `ISteamNetworkingMessages`, on its own channel (`0x5034`), only during online matches.
- When a match starts, it sends the opponent an 8-byte "I have this mod" message. If they don't have the mod, nothing
  else is sent.
- If they do, both sides exchange the character and color number, any changed color tables, and the number of the
  chosen in-game song. Your own music files and their names are never sent.
- The opponent's Steam ID is read from the game and used only as the address. It is not shown, logged or saved.
- It is **on by default**. To turn it off, use `TAB` > "Sharing", or set `share = off` under `[online]` in `p4u2im.ini`.
  With sharing off, nothing is sent or read.

How received messages are handled:

- Messages from anyone other than the current opponent are thrown away.
- Messages over 2,048 bytes, with the wrong header or version, or with a length that doesn't match are ignored.
  At most 2,000 messages are handled per match.
- Character, color and table numbers are range-checked before use.
- The content is only ever used as colors or as a song number. It is never used as code, text or a file path, and it is
  not written to disk. A song you don't own is not played.

## Files

Written, all in the game folder:

| File or folder | Contents |
|---|---|
| `p4u2im.ini`, `p4u2im_colors.ini` | Settings and edited colors |
| `p4u2im.log` | Log, started again each time the game starts |
| `p4u2im_rank.csv` | Your online match history. It has the opponent's character, grade, color and PSR, but no name or ID |
| `p4u2im_flow.txt` | Times between online matches, for measuring only. Off by default (`flow_log` under `[online]`) |
| `p4u2im_palettes\` | Palettes you export |
| `p4u2im_rec\` | Dummy recordings you save |
| `p4u2im_replay\` | Copies of the replays the game saved |
| `p4u2im_preview.dat` | Menu pictures made from your own game files |
| `p4u2im_music\` | Empty folder for your music, made when you choose "Add music" |

Read from elsewhere: `%APPDATA%\P4U2\Save` (the game's replays, only to copy them). Turn this off with `archive = false`
under `[replay]`.

Code: `src/win/mod.cpp`, `src/win/log.cpp`, `src/win/preview_build.cpp`, `src/core/palette_file.cpp`,
`src/core/recording.cpp`.

### Files from other people

- **Palettes** (`.p4pl`, `.hpl`) contain only colors and short texts. The size and header must match exactly, or the
  file is skipped (`src/core/palette_file.cpp`).
- **Music** is decoded by Windows' own Media Foundation (`src/win/music_decode.cpp`).
- **Don't use someone else's `p4u2im.ini` without reading it.** It can change memory addresses, and `chain_d3d9` can
  name another DLL to load.

## Game memory and hooks

- Function pointers are replaced in the Direct3D 9 tables (to draw), the game's import of `XInputGetState`, and four of
  the game's own input tables (to use the menus with a pad or stick). Code: `src/win/hooks.cpp`, `src/win/pad.cpp`.
- The game's program code is not patched. The function that writes to game memory refuses executable pages
  (`src/win/memory.cpp`).
- To change the music and load its own menu pictures, it calls a few of the game's functions, after checking that their
  first bytes are as expected (`src/win/jukebox.cpp`, `src/win/game_files.cpp`).
- "Start training" in the main menu writes your choices to the game's own match settings and asks the game to move on to
  the match. It works only in the offline main menu (`quickReady` and `startQuick` in `src/core/scene_control.cpp`).
- A gate decides what is allowed in each mode. If the mode can't be read or isn't on the list, features that affect a
  match stay off (`src/core/mode_gate.cpp`). In online matches, colors are written only after checking that the color
  data is outside the memory the game synchronizes between players (`outsideSync` in `src/core/controller_color.cpp`).

## Keyboard

It checks only the keys used for its own shortcuts and menus, with `GetAsyncKeyState`, and reacts only while the game
window is in front. Keys are not logged. Code: `src/win/input.cpp`.

## Other programs and DLLs

- Loads the real `d3d9.dll`, plus `mfplat.dll` and `mfreadwrite.dll` for music, from the Windows system folder.
- If `d3d9_chain.dll` exists in the game folder, it loads that instead of the Windows `d3d9.dll`. This is for DXVK or
  ReShade.
- "Restart game" runs `P4U2_Reboot.bat`, which comes with the game. "Add music" opens the music folder in Explorer.
  It starts no other programs.

## Installer

`install.bat` runs `release/setup/install.ps1` with `-ExecutionPolicy Bypass`, which applies to that run only. The script:

- reads the Steam location from the registry to find the game folder
- copies `d3d9.dll` there, and offers to rename an existing one from another mod to `d3d9_chain.dll`
- removes the "downloaded from the internet" mark from the copied `d3d9.dll`

If you'd rather not run it, copy `d3d9.dll` by hand.

## Checking it yourself

- **The safest way is to build it from this source** (see [README.md](README.md#build-it-yourself)) and use your own `d3d9.dll`.
- To check the release file: the `d3d9.dll` in the v17 zip was compared with one built from this source using MSVC
  19.44.35230. Only 7 of its 1,304,064 bytes differed: a compiler-made name that depends on the folder the source
  is in. The build time stored in the file also changes if you build at another moment. SHA-256 of the `d3d9.dll` in the v17 zip:
  `4fd78a8f816a52eeb4a244eb2ab97e9889f60cc7f7b7b68d297e7e2c05e73524`
- To list every place that sends data, starts a program, loads a DLL or writes a file:

```sh
grep -rnE "SendMessageToUser|CreateProcess|ShellExecute|LoadLibrary|ofstream|_wfopen|copy_file|CreateDirectory" src
```

## Reporting a problem

Please open an issue. If it could be used to harm other players, use "Report a vulnerability" on the Security tab (if it
is available), or ask for a private contact without posting the details.
