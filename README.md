# USF4Access – Accessibility mod for Ultra Street Fighter IV

[English](#english) | [Deutsch](#deutsch)

---

## English

USF4Access makes **Ultra Street Fighter IV** (Steam, PC) playable for blind players. Menus are read aloud, and fights get orientation tones and announcements. It is made by a blind gamer for blind gamers.

> **Pre-release / test version.** Current version: **0.1.3**. Download: [Releases](https://github.com/grybyx/USF4-Access/releases).

### About the game

Ultra Street Fighter IV is the final edition of Capcom's Street Fighter IV, the 2D fighting game with 3D graphics that brought the genre back in 2009. It has 44 fighters, two meters for powerful moves (Super and Ultra combos), arcade, versus, training, challenge and online modes.

Steam page: [Ultra Street Fighter IV on Steam](https://store.steampowered.com/app/45760/)

### Features

- Spoken menus via SAPI, Windows OneCore voices or your screen reader (NVDA, JAWS and others, also braille). Voice and mod language follow the game language (German or English).
- Main menu, settings windows with name, value, position and help text, pause menus, dialogs, player data, character select, costume and ultra select.
- Fight tones: round start, opponent tone (direction, distance, health, jumping), side switch bells, low health warning, "opponent weak", "super ready", "ultra ready", round and match result.
- Fight status on F5 or L3: health, meters, direction, distance and time.
- Spoken mod menu with all switches, shown before the game at the first start (F11 or View + R3).
- Online protection: the mod menu (which pauses the game) is locked during online fights and in the multiplayer mode.

### Installation

1. In Steam: right-click Ultra Street Fighter IV, Manage, Browse local files.
2. Extract the release ZIP into this folder (`dinput8.dll` next to `SSFIV.exe`, plus the folder `USF4Access`).
3. Start the game through Steam.

Uninstall: delete `dinput8.dll` and the folder `USF4Access`. The full manual is in the ZIP (`USF4Access_README.txt`, German: `USF4Access_LIESMICH.txt`).

### Online play

Ultra Street Fighter IV has no anti-cheat system. The mod changes no game files and nothing that is sent to other players; it only reads values and plays sounds. The mod menu is locked online because it pauses the game. Online play is still at your own risk, CAPCOM does not support mods.

### Building

Requirements: MinGW-w64 (i686), Go, Python 3, zip. Prism for Windows x64 for the package.

```sh
./build.sh
PRISM=/path/to/prism-windows-x64 ./package.sh 0.1.3
```

### Links

- Donation: [buymeacoffee.com/blindretrogamer](https://buymeacoffee.com/blindretrogamer/)
- Accessibility Mods by Grybyx: [github.com/grybyx](https://github.com/grybyx/)

### License

GNU General Public License v3.0, see [LICENSE](LICENSE). Third-party parts (Prism under MPL-2.0, Go, addresses and data layouts from sf4e under the MIT License): see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Ultra Street Fighter IV belongs to CAPCOM; this project is not affiliated with CAPCOM.

---

## Deutsch

USF4Access macht **Ultra Street Fighter IV** (Steam, PC) für blinde Spieler spielbar. Menüs werden vorgelesen, Kämpfe bekommen Orientierungstöne und Ansagen. Von einem blinden Gamer für blinde Gamer.

> **Vorabversion / Testversion.** Aktuelle Version: **0.1.3**. Download: [Releases](https://github.com/grybyx/USF4-Access/releases).

### Über das Spiel

Ultra Street Fighter IV ist die letzte Ausgabe von Capcoms Street Fighter IV, dem 2D-Prügelspiel mit 3D-Grafik, das 2009 das Genre zurückbrachte. Es bietet 44 Kämpfer, zwei Leisten für starke Angriffe (Super- und Ultra-Kombos) sowie Arcade-, Versus-, Trainings-, Herausforderungs- und Online-Modi.

Steam-Seite: [Ultra Street Fighter IV auf Steam](https://store.steampowered.com/app/45760/)

### Funktionen

- Gesprochene Menüs über SAPI, Windows-OneCore-Stimmen oder den Screenreader (NVDA, JAWS und andere, auch Braille). Stimme und Mod-Sprache folgen der Spielsprache (Deutsch oder Englisch).
- Hauptmenü, Einstellungsfenster mit Name, Wert, Position und Hilfetext, Pausenmenüs, Dialoge, Spielerdaten, Charakterauswahl, Kostüm- und Ultra-Auswahl.
- Kampftöne: Rundenbeginn, Gegnerton (Richtung, Abstand, Energie, Sprung), Glocken beim Seitenwechsel, Warnung bei wenig Energie, „Gegner schwach“, „Super bereit“, „Ultra bereit“, Runden- und Kampfergebnis.
- Kampfstatus mit F5 oder L3: Energie, Leisten, Richtung, Abstand und Zeit.
- Gesprochenes Mod-Menü mit allen Schaltern, beim ersten Start vor dem Spiel (F11 oder Ansicht + R3).
- Online-Schutz: Das Mod-Menü (es hält das Spiel an) ist in Online-Kämpfen und im Mehrspielerkampf-Modus gesperrt.

### Installation

1. In Steam: Rechtsklick auf Ultra Street Fighter IV, Verwalten, Lokale Dateien durchsuchen.
2. Das Release-ZIP in diesen Ordner entpacken (`dinput8.dll` neben `SSFIV.exe`, dazu der Ordner `USF4Access`).
3. Das Spiel über Steam starten.

Deinstallieren: `dinput8.dll` und den Ordner `USF4Access` löschen. Die vollständige Anleitung liegt im ZIP (`USF4Access_LIESMICH.txt`, Englisch: `USF4Access_README.txt`).

### Online spielen

Ultra Street Fighter IV hat kein Anti-Cheat-System. Der Mod ändert keine Spieldateien und nichts, was an andere Spieler geht; er liest nur Werte und spielt Töne. Das Mod-Menü ist online gesperrt, weil es das Spiel anhält. Online-Spiel bleibt auf eigenes Risiko, CAPCOM unterstützt keine Mods.

### Bauen

Benötigt: MinGW-w64 (i686), Go, Python 3, zip. Für das Paket Prism für Windows x64.

```sh
./build.sh
PRISM=/pfad/zu/prism-windows-x64 ./package.sh 0.1.3
```

### Links

- Spende: [buymeacoffee.com/blindretrogamer](https://buymeacoffee.com/blindretrogamer/)
- Accessibility Mods by Grybyx: [github.com/grybyx](https://github.com/grybyx/)

### Lizenz

GNU General Public License v3.0, siehe [LICENSE](LICENSE). Fremdteile (Prism unter MPL-2.0, Go, Adressen und Datenaufbau aus sf4e unter der MIT-Lizenz): siehe [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Ultra Street Fighter IV gehört CAPCOM; dieses Projekt steht in keiner Verbindung zu CAPCOM.
