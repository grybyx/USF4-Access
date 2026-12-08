USF4Access 0.1.3 – Accessibility mod for Ultra Street Fighter IV
================================================================

New in version 0.1.3
- Online protection: during online fights and in the multiplayer battle mode the mod menu is locked, because it pauses the game (see "Online play").
- Side switch: the bells no longer ring several times when the fighters stand on top of each other.

Version 0.1.2
- Menus with settings are now read while moving: name, current value, position and help text. This covers the arcade, versus and training settings after choosing a mode, the options with all sub pages (sound, display, graphics, controls), pause menus, dialogs and player data.
- When only the value changes (left/right), only the new value is announced.
- Customize character (after picking a fighter): row and value are announced, for example "Costume: Alternate 1", "Color: 3", "Edition: USFIV".
- Ultra select: the ultra under the cursor is announced with its position.
- Lists such as the key bindings are no longer read all at once.

Version 0.1.1
- Texts the game sends as identifiers (for example ID_DLG_0015) are now read as real text.
- Main menu: moving up and down announces the selected item with position and description; opening it also announces the page title.
- Character select: the name of the character under the cursor is announced while moving, not only on confirm.
- Ultra select: the ultra names are read when it opens.
- F4 reads the game's key bar, Shift+F4 the mod's keys.
- Only safe game texts are spoken (no internal names like swan_tm anymore).

Version 0.1.0 (first test version)
- Mod menu with all switches, shown before the game at the first start.
- Mod language and voice follow the game language automatically (German or English).
- Game texts are read aloud: menus, descriptions, dialogs and messages. With the description of a menu item the mod also says its name. First version, it will be improved with your tests.
- Character select: the name of the character under the cursor is announced (if the game reports it as expected).
- In fights:
  - Tone as soon as the round begins and you can fight.
  - Opponent tone: side = direction, faster = closer, lower = opponent has less health, clearly higher = opponent jumps.
  - Side switch: three bright bells from the new direction (optionally with an announcement).
  - Low health warning, "opponent weak", "super ready" and "ultra ready".
  - Round won or lost, draw, match won or lost.
  - F5 or L3: health of both fighters, super and ultra meter, direction, distance and time.
- The mod finds your side (player 1 or 2) by checking which fighter moves with your stick. It can also be set in the mod menu.


Installation
------------
1. Open the game folder: in Steam right-click Ultra Street Fighter IV, Manage, Browse local files. SSFIV.exe is there.
2. Extract the contents of this ZIP into that folder. Afterwards you have:
   - dinput8.dll (next to SSFIV.exe)
   - the folder USF4Access with USF4AccessSpeech.exe
   - this manual and USF4Access_Daten_sammeln.bat
3. Start the game through Steam as usual.

At the first start a small setup window with the spoken mod menu appears before the game. Only "Save" (or F11 or Start) starts the game.

Uninstall: delete dinput8.dll and the folder USF4Access from the game folder.


Keys in game
------------
Ctrl (alone)      Stop speech
F10               Stop speech
F9                Repeat last announcement
F2                Read the texts that appeared last
F3                Repeat the last selection
F4                Game key bar (Shift+F4: mod keys)
F5                Fight status: health, meters, direction, distance, time
F7 / Shift+F7     Speech rate faster / slower
F11               Open the mod menu (the game pauses while it is open; locked online)
F12               Write a marker to the log (when something looks wrong)
Ctrl+F12          Marker with all values (for development)

Controller (changeable in the mod menu)
View and R3 together       Open the mod menu
L3 (press left stick)      Fight status
R3 (press right stick)     Repeat last announcement
PlayStation names: View = Share/Create, L3/R3 = press the sticks.


Mod menu
--------
Keyboard: up/down arrow selects, left/right arrow changes, Enter or Space toggles or opens, F1 explains the entry, Backspace goes back, F11 saves and closes.
Controller: D-pad or left stick selects and changes, A toggles, Y explains, B goes back, Start saves and closes.

Submenus: Language and voice (speech output SAPI, OneCore or screen reader), Reading, Fight, Tones and volume (with "Play all tones"), Controller, Advanced. Then Donation, Accessibility Mods by Grybyx, Save and Discard.


Fight tones
-----------
All tones can be heard in the mod menu under Tones and volume with "Play all tones".
- Two rising tones: the round begins, you can fight.
- Short tone from the opponent's direction: opponent tone. Faster = closer, lower = less health, clearly higher = jumping.
- Three bright bells: the opponent switched sides, they come from the new direction.
- Two low hard tones: your health is low.
- Falling tone from the opponent's side: opponent weak.
- Two bright tones: super or ultra meter ready.
- Three rising tones: round won. Three falling tones: round lost.


Speech output
-------------
In the mod menu under Language and voice you can choose:
- SAPI voices (default, USF4AccessSpeech.exe),
- Windows OneCore voices,
- Screen reader: the mod speaks through NVDA, JAWS or another running screen reader (also braille). Voice and rate are then set by the screen reader.
OneCore and screen reader use the Prism library (USF4Access\prism.dll, USF4AccessSpeech64.exe).


Notes
-----
- This first version is a test version. Fights use known values of the game and should already work. Menus are read from the texts the game sends to its menu graphics; this will be refined with your logs.
- No game setting has to be changed for the mod.


Online play
-----------
- Ultra Street Fighter IV has no anti-cheat system (no VAC). The mod does not change game files, fight values or inputs that are sent to other players; it only reads values and plays sounds. It gives you no advantage beyond information that sighted players see on screen.
- The mod menu pauses the game while it is open. Online this would cause lag or a disconnect, so the mod menu (F11, View+R3) is locked during online fights and while "Multiplayer battle" is selected in the main menu. Change your mod settings before going online.
- Arcade fight requests from Steam players are recognized as online fights as soon as the fight starts.
- All other keys (F2 to F12, L3, R3) also work online.
- Online play is still at your own risk: CAPCOM does not support mods.


If something does not work
--------------------------
Double-click USF4Access_Daten_sammeln.bat in the game folder. It puts a ZIP file with date and time on the desktop (logs, settings, crash reports). Please send this ZIP, ideally with a sentence about what happened when.

The mod's files are in the folder USF4Access (settings USF4Access.ini, log USF4Access.log, subfolder Protokolle). If the game folder is read-only, they are in %LOCALAPPDATA%\USF4Access.


Links
-----
Donation: https://buymeacoffee.com/blindretrogamer/
Accessibility Mods by Grybyx: https://github.com/grybyx/
Ultra Street Fighter IV on Steam: https://store.steampowered.com/app/45760/


License
-------
USF4Access is licensed under the GNU General Public License v3.0 (USF4Access\LICENSE.txt). Copyright (c) 2026 Christian Ohrens (Grybyx).
Addresses and data layouts of the battle system come from the sf4e project (MIT License). The speech server is written in Go. Prism (prism.dll) is licensed under the MPL-2.0 (https://github.com/ethindp/prism). Licenses in USF4Access\THIRD_PARTY_NOTICES.txt and USF4Access\licenses\.
Ultra Street Fighter IV belongs to CAPCOM. The mod does not change any game files.
