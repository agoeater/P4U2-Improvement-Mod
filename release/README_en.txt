P4U2 Improvement Mod  v18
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
From v18 on, the mod asks "Update now?" in the main menu when a new version is out. Only if you choose "Update" does it
download d3d9.dll from the GitHub release page and replace the file (it checks that the file matches the published one;
the previous version is kept as p4u2im_old.dll). For this it looks up the version number on GitHub at every start.
It sends only a normal web request, never your settings or records. To stop it: TAB > "Update" > "Check at startup".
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
On a stick or pad, pause the game in Training Mode or a replay and press SELECT (BACK) to open the menus. Press it
again to switch between them.
Tools (TAB) open anywhere, including menus and matches, and list only what works there.
These keys are not passed to the game (by default the game also uses TAB as START; change it in [keys] if you need it).

== Features ==
- Hitboxes, frame meter, frame advantage, damage and combo scaling (Training, replays, offline versus)
- Change character, color, Persona, glasses, stage and music without leaving Training Mode, with previews
- Dummy actions: moves on wake-up, after blocking and after being hit, and Burst during hitstun
- Hitbox display: press Enter on TAB > "Hitboxes" to show or hide hurtboxes, attack boxes, push boxes, throw range and the
  cross at the feet one by one, and 1P or 2P separately. You can also change the outline width and fill opacity.
- Tools: pause and frame step, save states (4), saving and editing dummy recordings, rewinding a replay and taking
  control from any point, hiding the life gauge, music, color editor, button assignment, V-Sync, restarting the game
- Skip the versus screen with a button (offline)
- History of your online grade, color and PSR, plus ping and rollback during matches
- Start training from the main menu: press HOME there, pick characters, stage, music and which side you control (1P or
  2P), and go straight in. It remembers your last setup, so HOME and confirm is enough. The first time, enter Training
  Mode the normal way once.
- The scaling row also shows each character's combo rate, the Shadow type (90%) and an opponent in Awakening (62.5%)
The pictures in the HOME menu are made from your own game files the first time you open it.

== Palettes (color files you make yourself) ==
- The game folder has a p4u2im_palettes folder with one folder per character. Put .p4pl files there.
- To use one: press TAB > Color > "Palette" and pick it with left/right. It applies to the current
  color number.
- To make one: change the colors on the same screen and choose "Export". You get a single .p4pl file you can share.
- .hpl files work too: name_00.hpl is the character, _01 the Persona, _02 to _07 the effects.
- BBCF .cfpl files can't be used (different characters and color layout).
- Outside a match, pick the character and color number first. Colors also show in online
  matches (only on your own screen; "Online" on the same screen turns this off).

== Playing your own music ==
- TAB > "Add music" opens a window where you choose your files (.mp3, .m4a, .aac, .wav, .wma or .flac, several at once).
- They are copied to the p4u2im_music folder and listed after the game's songs in "Music". Where music can be changed, the
  song starts right away. You can also put files in that folder yourself and reopen TAB. Delete them there to remove them.
- For online matches, pick one in "Match music".
- Up to 20 minutes per song. Loudness is matched to the game's music, songs loop from the start, and the game's BGM
  volume setting applies.
- Your songs play only on your side. Neither the file nor its name is sent to your opponent.

== Online ==
In online matches the mod changes only the colors you see and the music you hear (and the length of the versus screen, if you
turn that on below). It never touches the match itself.
- Sharing: with an opponent who has the same mod, you exchange colors and the "Match music" chosen in TAB. If both picked
  a song, player 1's song plays. Songs you don't own are not played. "Sharing" in TAB can be set to colors only or off.
- To do this, the mod sends your opponent one short "I have this mod" message. Their Steam ID is used only as the address;
  names and IDs are never shown or saved. With "Sharing" off and "Versus screen" on Show, nothing is sent.
- Versus screen (off by default, experimental): set it to Skip in TAB to skip the versus screen automatically. It works only in
  player matches with just two people in the room, when your opponent also has v18 or later set to Skip. Both sides move on
  together once both have finished loading.
There is no official guarantee that playing online with a mod installed is allowed. If in doubt, uninstall it first.
During a match, F4 cycles: hide the graph at the bottom right > hide all > show all.

== With DXVK, ReShade and similar ==
If the folder already has another d3d9.dll, install.bat offers to rename it to d3d9_chain.dll and use both.
Not every combination is certain to work. If yours doesn't, uninstall this mod.

== Troubleshooting ==
- p4u2im.log in the game folder says what happened.
- Antivirus software may quarantine d3d9.dll (it is an unsigned DLL that hooks into the game). If the mod suddenly stops
  working, check the quarantine list. Only restore the file if you trust where you got it.
- If the settings get broken, delete p4u2im.ini. It is created again at the next start.
- If changing the music crashes the game, add these two lines to p4u2im.ini: [tools] and bgm_live = false
