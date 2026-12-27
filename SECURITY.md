# What this mod does to your PC

[日本語](SECURITY.ja.md)

This mod was written with AI (Claude) and has not had an independent security review. This page describes what the code
does, and points to the files where you can check each statement. If you find something that doesn't match, please open
an issue.

## Short version

- It runs inside the game's own process, as a `d3d9.dll` that the game loads. It doesn't open or change other processes.
- It creates two kinds of network traffic: small messages through Steam, to your current opponent and to the people in
  your Player Match room, and a check for new versions on GitHub over HTTPS. It has no telemetry.
- It never downloads or replaces files. (v18 to v24 could update themselves when you chose "Update". This was removed in v25.)
- It writes files only in the game folder. All of them start with `p4u2im`.
- The DLL doesn't touch the registry.
- It uses no third-party libraries.

## Network: messages to your opponent

Code: [src/win/steam_net.cpp](src/win/steam_net.cpp) (sending and receiving), [src/core/share.cpp](src/core/share.cpp)
(format and checks), [src/core/controller_share.cpp](src/core/controller_share.cpp) (when it runs).

- Uses Steam's `ISteamNetworkingMessages`, on its own channel (`0x5034`), only during online matches.
- When a match starts, it sends the opponent an 8-byte "I have this mod" message. If they don't have the mod, nothing
  else is sent.
- If they do, both sides exchange the character and color number, any changed color tables, and the number of the
  chosen in-game song. From v22 on, they also exchange one checksum for each of the eight color tables in use, and send the
  tables that the other side doesn't have. This is how colors added by replacing game files are shared: only the colors are
  sent, never the files. Your own music files and their names are never sent.
- If you turned on skipping the versus screen (`card_skip` under `[online]`, off by default), it also sends one small
  number: whether you want to skip, and whether your game has finished loading.
- The same goes for the input delay (`input_delay`, game default at first) and rematches (`rematch`, off by default): the
  frames you picked and whether they are in use, and your answer to "Rematch?", are sent as small numbers.
- If you turned on choosing character values for online training (`train_set`, off by default), the values you picked for your
  characters and whether they are in use are sent as small numbers too.
- The opponent's Steam ID is read from the game and used only as the address. It is not shown, logged or saved.
- It is **on by default**. To turn it off, use `TAB` > "Sharing", or set `share = off` under `[online]` in `p4u2im.ini`.
  With sharing, the versus screen skip, the input delay, rematches and the character values all off, none of these messages are sent or read.
  The room message below has its own switch.

How received messages are handled:

- Messages from anyone other than the current opponent are thrown away, and at most 2,000 messages are handled per match
  ([share.cpp](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/core/share.cpp#L210), [the limit](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/core/share.cpp#L13)).
- Messages over 2,048 bytes are ignored ([steam_net.cpp](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/win/steam_net.cpp#L78) when they arrive, [share.cpp](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/core/share.cpp#L44) again before
  use, [the limit](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/core/share.hpp#L33-L34)).
- Messages with the wrong header or version, or with a length that doesn't match, are ignored ([share.cpp](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/core/share.cpp#L44)).
- Character, color and table numbers, and the size of each kind of message, are checked before use ([share.cpp](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/src/core/share.cpp#L46-L139)).
- Tests: [size and count limits](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/tests/test_core.cpp#L4568-L4595), [malformed messages and other senders](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/tests/test_core.cpp#L4597-L4637).
- The content is only ever used as colors, as a song number, or as the versus screen, input delay, rematch and character value signals. It is
  never used as code, text or a file path. Colors and signals are not written to disk; the log only notes things like the
  character and color number, the song and the agreed delay. A song you don't own is not played.

## Network: who else in the room has this mod

Code: [src/core/room_mods.cpp](src/core/room_mods.cpp).

- In a Player Match room, the mod sends an 8-byte "I have this mod" message to **everyone in the room, including people
  who are only watching**, on a second Steam channel (`0x5035`). People with the mod answer with another 8 bytes. This is how
  you see who else has it, and it also means that **they can see that you have it**.
- Someone who doesn't answer gets the message at most four times while they stay in the room (at once, then at gaps of 3, 6 and 12
  seconds). The game itself shows them nothing.
- It sends and answers only to people the game currently lists in the room. The messages contain nothing else, and
  anything that isn't exactly one of the two 8-byte messages is ignored.
- The names of people with the mod are looked up through Steam on your PC and shown on your screen. Names and IDs are not
  saved, logged or sent. The log only says that someone was found.
- It is **on by default**. To turn it off, use `TAB` > "Mod users", or set `room_mods = false` under `[online]`. Then
  nothing is sent to the room and nothing is answered. It never runs in ranked matches.

## Names of people who join your room

Code: [src/core/join_notice.cpp](src/core/join_notice.cpp), and `nameOf` in [src/win/steam_net.cpp](src/win/steam_net.cpp).

- During a Player Match, the mod reads the game's list of people in the room. When someone new appears, it asks Steam (on
  your PC) for that person's display name and shows it with their ping for a few seconds.
- The name and ID are only used for the notice. They are not saved, logged or sent. The log only says that someone joined.
- It is **on by default**. To turn it off, use `TAB` > "Join notice", or set `join_notice = false` under `[online]`.

## Network: checking for updates

Code: [src/win/updater.cpp](src/win/updater.cpp) (the request, and opening the browser), [src/core/update.cpp](src/core/update.cpp)
(reading the answer), [src/core/controller_update.cpp](src/core/controller_update.cpp) (the message on screen).

- A few seconds after the game starts, it reads this repository's public release list from `api.github.com`, once. It is
  an ordinary HTTPS request with the User-Agent `P4U2-Improvement-Mod`. No setting, ID or record is sent, but GitHub can
  see your IP address, as with any website.
- **On by default.** To turn it off, use `TAB` > "Update" > "Check at startup", or set `check = false` under `[update]`.
- If there is a newer version, it says so once, in the offline main menu, with a button that opens the release page in your browser.
- It only reads the list. The mod has no code that downloads or replaces files, so a taken-over GitHub account can't push anything
  to your PC through it. Check a new version yourself before you install it: the `d3d9.dll` is not signed.
- **v18 to v24 still have the old updater.** Please install v25 or later by hand. From v25 on, `d3d9.dll` is no longer attached to a
  release on its own, so the old updater finds nothing to download and only shows the release page.

## Files

Written, all in the game folder:

| File or folder | Contents |
|---|---|
| `p4u2im.ini`, `p4u2im_colors.ini` | Settings and edited colors |
| `p4u2im.log` | Log, started again each time the game starts. If the game crashes within 5 seconds of rewinding a replay or loading a state, it also gets the kind of error and code addresses (`src/win/crash_note.cpp`) |
| `p4u2im_rank.csv` | Your online match history. It has the opponent's character, grade, color and PSR, but no name or ID |
| `p4u2im_flow.txt` | Times between online matches, for measuring only. Off by default (`flow_log` under `[online]`) |
| `p4u2im_perf.csv`, `p4u2im_slow.csv` | Written after each match, to find the cause of choppy play: date, mode, frame rate, slow frames, mod time, ping, rollback and input delay. No names or IDs, and never sent. On by default (`perf_log` under `[online]`) |
| `p4u2im_palettes\` | Palettes you export |
| `p4u2im_rec\` | Dummy recordings you save |
| `p4u2im_replay\` | Copies of the replays the game saved |
| `p4u2im_preview.dat` | Menu pictures made from your own game files |
| `p4u2im_music\` | Copies of the songs you pick with "Add music" |

Read from elsewhere: `%APPDATA%\P4U2\Save` (the game's replays, only to copy them; turn this off with `archive = false`
under `[replay]`), and the songs you pick with "Add music".

Code: `src/win/mod.cpp`, `src/win/log.cpp`, `src/win/preview_build.cpp`, `src/core/palette_file.cpp`,
`src/core/recording.cpp`.

### Files from other people

- **Palettes** (`.p4pl`, `.hpl`) contain only colors and short texts. The size and header must match exactly, or the
  file is skipped (`src/core/palette_file.cpp`).
- **Music** is decoded by Windows' own Media Foundation (`src/win/music_decode.cpp`).
- **`p4u2im.ini`** can change only the normal settings on a fixed list: keys, colors, display, dummy, tools and online options
  (`sections` and `extraSettings` in `src/core/defaults.cpp`). Memory addresses, offsets and the way the mod tells which mode the game is in
  are compiled in. If a file contains them, `userSettings` drops them before anything reads them, and the log names them.
  The file can't name a DLL, a function or a hook ([test](https://github.com/agoeater/P4U2-Improvement-Mod/blob/v25/tests/test_core.cpp#L6531-L6584)). It can still turn on any normal option, such as auto login or
  ranked entry, so look through a file you got from someone else.
- **With v24 or older, don't use someone else's `p4u2im.ini`.** There it could change memory addresses, get around the check that keeps
  hitboxes and training features offline, and name any DLL to load with `chain_d3d9`. All of this was removed in v25.
- **DLLs:** any DLL placed in the game folder as `d3d9.dll` or `d3d9_chain.dll` runs with full access to your account. Only use ones you trust.

## Game memory and hooks

- Function pointers are replaced in the Direct3D 9 tables (to draw, and to color the cut-ins), the game's import of `XInputGetState`, and four of
  the game's own input tables (to use the menus with a pad or stick, and to delay your inputs with "Practice delay", which
  works only in training). Code: `src/win/hooks.cpp`, `src/win/pad.cpp`, `src/core/input_delay.hpp`.
- The game's program code is not patched. The function that writes to game memory refuses executable pages
  (`src/win/memory.cpp`).
- For cut-ins, the mod changes the 256 colors in the small picture that the game hands to Direct3D while a match loads
  (`hkUnlockRect` in `src/win/hooks.cpp`). It does this only when the call comes from the one place in the game that prepares
  cut-ins, and doesn't write to the game's own memory for it.
- To change the music and load its own menu pictures, it calls a few of the game's functions, after checking that their
  first bytes are as expected (`src/win/jukebox.cpp`, `src/win/game_files.cpp`).
- "Start training" writes your choices to the game's own match settings and asks the game to move on to the match. It works
  only on the title screen, in the offline main menu and in training character select (`quickReady` and `startQuick` in `src/core/scene_control.cpp`).
- **Auto login** and **ranked entry** (both off by default) call the function that the game's own online menu uses when you pick an item
  (`src/win/room_ready.cpp`), after checking its first bytes. Ranked entry also writes the character, color, navigator and search conditions you chose
  to the places where the game keeps them, and presses Confirm on the game's own questions (`src/core/rank_entry.cpp`). It writes only while you
  are not entered, never starts once an opponent is found, and does nothing during a match. After a change it calls one more game function to refresh the text in
  the ranked menu.
- In Player Match rooms with just two people, and only if both players turned the option on:
  - **Input delay** writes the agreed number to the game's input counters at the start of each round, before any input is
    stored (`src/core/net_delay.cpp`). If the two sides don't match, the rest of the match uses the game's own 3 frames.
  - **Rematch** calls the game's own function for choosing "Ready" in the room (`src/win/room_ready.cpp`), and presses
    Confirm or a direction for you on the results screen and in character select (`src/core/rematch.cpp`). It never
    presses anything during a match.
  - **Character values in online training** replaces two more pointers, in the tables of functions that the game uses for its
    characters, so that the mod can answer when the game asks for these values. For each one, it makes that small piece of memory
    writable for a moment and restores the protection right after. The pointers are put back when the feature is no longer in
    use. It answers only in online training, with the values both players agreed on
    (`src/win/train_hook.cpp`, `src/core/train_set.cpp`).
- A gate decides what is allowed in each mode. If the mode can't be read or isn't on the list, features that affect a
  match stay off (`src/core/mode_gate.cpp`). In online matches, colors are written only after checking that the color
  data is outside the memory the game synchronizes between players (`outsideSync` in `src/core/controller_color.cpp`).

## Keyboard

It checks only the keys used for its own shortcuts and menus, with `GetAsyncKeyState`, and reacts only while the game
window is in front. Keys are not logged. Code: `src/win/input.cpp`.

## Other programs and DLLs

- Loads the real `d3d9.dll`, plus `mfplat.dll` and `mfreadwrite.dll` for music and `winhttp.dll` for the update check, from the Windows system folder.
- If `d3d9_chain.dll` exists in the game folder, it loads that instead of the Windows `d3d9.dll`. This is for DXVK or
  ReShade. The name and folder are fixed and can't be changed in the settings (`src/win/proxy.cpp`).
- "Restart game" starts `P4U2.exe` again and closes the current game. The new one waits for the old one to end
  (`src/win/restart.cpp`). "Add music" shows the normal Windows
  "open file" window. The release page button in "Update" opens this repository in your browser. The address is fixed in the code. It starts no other programs.

## Installer

`install.bat` runs `release/setup/install.ps1` with `-ExecutionPolicy Bypass`, which applies to that run only. The script:

- reads the Steam location from the registry to find the game folder
- copies `d3d9.dll` there, and offers to rename an existing one from another mod to `d3d9_chain.dll`
- removes the "downloaded from the internet" mark from the copied `d3d9.dll`

If you'd rather not run it, copy `d3d9.dll` by hand.

## Checking it yourself

- **The safest way is to build it from this source** (see [README.md](README.md#build-it-yourself)) and use your own `d3d9.dll`.
- To check the release file: the `d3d9.dll` in the v25 release was compared with one built from this source using MSVC
  19.44.35230. Only 16 of its 1,680,896 bytes differed: two compiler-made names that depend on the folder the source is in,
  and the build time stored in the file. SHA-256 of the `d3d9.dll` in the v25 zip:
  `e692d96d36b94093a6943b8eb9aa64993e54f3b399e1b4fbcf79c6a2548d1a0a`
- To list every place that sends data, starts a program, loads a DLL or writes a file:

```sh
grep -rnE "SendMessageToUser|WinHttp|CreateProcess|ShellExecute|LoadLibrary|ofstream|_wfopen|copy_file|MoveFile|CreateDirectory" src
```

## Reporting a problem

Please open an issue. If it could be used to harm other players, use "Report a vulnerability" on the Security tab (if it
is available), or ask for a private contact without posting the details.
