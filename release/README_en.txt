P4U2 Improvement Mod  v25
For the Steam version of Persona 4 Arena Ultimax (unofficial)

== Read this first ==
- The game's license agreement (EULA) forbids modifying the game. This mod is not approved by ATLUS, SEGA or
  Arc System Works. Whether to use it is your decision, at your own risk.
- Checked with Steam build ID 9549348 (64-bit). If a game update changes the version, the mod turns itself off and
  tells you so on screen.
- No game file is changed. The mod is a single d3d9.dll placed in the game folder.

== Install, update, uninstall ==
1. Close the game and extract the whole zip.
2. Double-click install.bat. It finds the game folder by itself.
3. Start the game. If an info panel appears at the top left, it works.
To update, just run the install.bat of the new version (your settings and palettes are kept).
When a new version is out, the mod tells you in the main menu and can open the release page in your browser. It never
downloads or replaces files (the in-game update of v18 to v24 has been removed). To tell you, it looks up the version
number on GitHub at every start. It sends only a normal web request, never your settings or records.
To stop it: TAB > "Update" > "Check at startup".
To remove it, run uninstall.bat. It asks whether to delete your settings and records too.
By hand: put d3d9.dll next to P4U2.exe. Delete it to uninstall.

== Language ==
The mod follows the language of Windows. To change it, press TAB at any time and use "Language" at the bottom.
Japanese, English, Simplified Chinese, Korean, Portuguese and Spanish are available.

== Keys (change them under [keys] in p4u2im.ini) ==
F1  Info panel              F2  Hitboxes              F3  Frame meter
F4  Online record and connection                      F5  Damage display
F6  Save state              F7  Load state            F8  Pause
F9  Frame step              F10 Reload settings       F11 Dummy actions
DELETE  Reset the damage display                      TAB  Tools
HOME  Change character, color, stage and music
While paused with F8, a bar at the bottom of the screen shows the keys to resume and to step.
On a stick or pad, pause the game in Training Mode or a replay and press SELECT (BACK) to open the menus. Press it
again to switch between them.
Close a menu with Esc (START on a pad), or with the key that opened it. In Dummy actions, B / Backspace sets an action to None.
Tools (TAB) open anywhere, including menus and matches, and list only what works there.
These keys are not passed to the game (by default the game also uses TAB as START; change it in [keys] if you need it).

== Features ==
- Hitboxes, frame meter, frame advantage, damage and combo scaling (Training, replays, offline versus)
- The frame meter stops when both players can act again and shows the frame count of each part. TAB > "Frames" can switch it
  back to constant scrolling.
- Change character, color, Persona, glasses, stage and music without leaving Training Mode, with previews
- Dummy actions: moves on wake-up, after blocking and after being hit, including Bursts
- Hitbox display: press Enter on TAB > "Hitboxes" to show or hide hurtboxes, attack boxes, push boxes, throw range and the
  cross at the feet one by one, and 1P or 2P separately. You can also change the outline width and fill opacity.
  Blue hurtboxes are invincible to some attacks only, with a label: Head, Foot, Chest or Proj.
- Practice delay: TAB > "Practice delay" delays your own inputs by 1 to 6 frames in Training Mode, so you can get used to
  online play (the online default is 3). It works only in Training Mode.
- Tools: pause and frame step, save states (4), saving and editing dummy recordings, rewinding a replay and taking
  control from any point, hiding the life gauge, music, color editor, button assignment, V-Sync, restarting the game
- Skip the versus screen with a button (offline and replays)
- History of your online grade, color and PSR, plus ping and rollback during matches
- Start training from the title screen, the main menu (also after opening NETWORK) or training character select: press HOME there, pick characters, stage, music and which
  side you control (1P or 2P), and go straight in. It remembers your last setup, so HOME and confirm is enough. The
  first time, enter Training Mode the normal way once.
- The scaling row also shows each character's combo rate, the Shadow type (90%) and an opponent in Awakening (62.5%)
The pictures in the HOME menu are made from your own game files the first time you open it.

== Palettes (color files you make yourself) ==
- The game folder has a p4u2im_palettes folder with one folder per character. Put .p4pl files there.
- To use one: press TAB > Color > "Palette" and pick it with left/right. It applies to the current
  color number.
- To make one: change the colors on the same screen and choose "Export". You get a single .p4pl file you can share.
  Left/right changes a color value by 1, and LB/RB by 10. Hold the key to keep going.
- .hpl files work too: name_00.hpl is the character, _01 the Persona, _02 to _07 the effects.
- BBCF .cfpl files can't be used (different characters and color layout).
- Outside a match, pick the character and color number first. Colors also show in online
  matches (only on your own screen; "Online" on the same screen turns this off).
- Cut-ins (supers, Awakening, Instant Kill and so on) use the same colors. The game paints them while a match loads, so
  if you change colors during a match, the cut-ins follow the next time a match loads.

== Playing your own music ==
- TAB > "Add music" opens a window where you choose your files (.mp3, .m4a, .aac, .wav, .wma or .flac, several at once).
- They are copied to the p4u2im_music folder and listed after the game's songs in "Music". Where music can be changed, the
  song starts right away. You can also put files in that folder yourself and reopen TAB. Delete them there to remove them.
- You can also add music on the title screen and in the main menu.
- The song you pick in training is remembered and plays whenever you enter training. You can also pick it in HOME > "Music".
  To stop, pick one of the game's songs.
- For online matches, pick one in "Match music".
- Up to 20 minutes per song. Loudness is matched to the game's music, songs loop from the start, and the game's BGM
  volume setting applies.
- Your songs play only on your side. Neither the file nor its name is sent to your opponent.

== Online ==
In online matches the mod changes only the colors you see and the music you hear. The length of the versus screen, the
input delay, automatic rematches and the character values in online training change only if you turn those on below.
- Sharing: with an opponent who has the same mod, you exchange colors and the "Match music" chosen in TAB. If both picked
  a song, player 1's song plays. From v22 on, colors you added by replacing game files are sent too, if both have v22. Songs you don't own are not played. "Sharing" in TAB can be set to colors only or off.
- To do this, the mod sends your opponent one short "I have this mod" message. Their Steam ID is used only as the address;
  their ID is never shown and their name is never saved. With "Sharing" off, "Versus screen" on Show,
  "Input delay" on Game default, "Rematch" on Don't use, "Training: character" on Game default and "Mod users" on Off, nothing is sent.
- Versus screen (off by default, experimental): set it to Skip in TAB to skip the versus screen automatically. It works only in
  player matches with just two people in the room, when your opponent also has v18 or later set to Skip. Both sides move on
  together once both have finished loading.
- Input delay (game default at first, experimental): the game always uses 3 frames, whatever the connection. TAB lets you pick
  0 to 6 frames. It works only in player matches with just two people in the room, when your opponent has also picked a value
  with v20 or later. Both players use the higher value. Choose it before character select ends. A lower value feels faster but
  gives both players more rollback.
  Rule of thumb: 1 frame for every 60 ms of ping (60 ms = 1, 120 ms = 2, 180 ms = 3). If you notice rollback, add one more.
- Rematch (off by default, experimental): set it to "Ask after each match" in TAB and the results screen asks "Rematch?".
  It works only in player matches with just two people in the room, when your opponent also has it on with v20 or later.
  If both choose "Yes", the mod moves past the results screen, readies up in the room and confirms the same character and color
  in character select, behind a "Rematch" screen. Pick "Yes, and save the replay" to keep the replay ("Yes" alone does not
  save it). Confirm and Cancel are the same buttons as in the game's menus. To take over, press Cancel in the room or in
  character select. Not available in ranked matches or rooms with three or more people.
- Training: character (game default at first, experimental): when you turn on the character-specific setting in online training,
  the game uses fixed values (for example, 55 points for Junpei). TAB > "Training: character" lets you choose the values for your
  own character. It works only in player matches with just two people in the room, when the other player also has v22 or later
  with "Choose values" on. They choose the values for their character. Choose before character select, and also turn on the
  character-specific setting in the game's training options. If it isn't working, the panel at the top left says why.
- Mod users (on by default, experimental): in player match rooms, the panel at the top left (F1) and TAB list the names of the people
  who have this mod. To find out, the mod sends everyone in the room, spectators included, a short "I have this mod" message, so
  they can see that you have it too. They need v21 or later with this turned on (people with v18 to v20 show up once you play
  them). Names are only shown, never saved or sent. Set "Mod users" to Off in TAB to stop the messages as well.
- Join notice (on by default, experimental): when someone joins the room during a player match, their name and their ping to
  the host appear at the top of the screen for a few seconds (their ping to you if you are the host). The mod only reads
  values the game already has, and the match is not affected. The name is only shown, never saved or sent. Turn it off with
  "Join notice" in TAB.
- Auto login (off by default): set "Auto login" to On in TAB and the mod logs in to the network once, when you reach the main
  menu after starting the game.
- Ranked entry (off by default, experimental): in TAB > "Ranked entry", pick your character, color, navigator, search
  conditions and so on. Set it to "At startup" and the mod enters ranked after the auto login, following a 5-second countdown.
  Any button stops the countdown. You can also enter right away from the same screen.
  While entered, press HOME in the ranked menu to change your setup and enter again without character select. The mod cancels
  the entry first and then enters again. It can't be used once an opponent is found, and it does nothing during matches.
There is no official guarantee that playing online with a mod installed is allowed. If in doubt, uninstall it first.
During a match, F4 cycles: hide the graph at the bottom right > hide all > show all.

== With DXVK, ReShade and similar ==
If the folder already has another d3d9.dll, install.bat offers to rename it to d3d9_chain.dll and use both.
Not every combination is certain to work. If yours doesn't, uninstall this mod.

== Troubleshooting ==
- p4u2im.log in the game folder says what happened.
- If the game feels choppy, p4u2im_perf.csv and p4u2im_slow.csv show whether the connection, the game or the mod is the
  cause (written after each match, no names, never sent).
- Antivirus software may quarantine d3d9.dll (it is an unsigned DLL that hooks into the game). If the mod suddenly stops
  working, check the quarantine list. Only restore the file if you trust where you got it.
- If the settings get broken, delete p4u2im.ini. It is created again at the next start.
- If changing the music crashes the game, add these two lines to p4u2im.ini: [tools] and bgm_live = false
