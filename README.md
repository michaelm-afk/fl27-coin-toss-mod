# Coin Toss Mod 1.0.0 for SP Football Life 2027

*Kurze deutsche Fassung weiter unten.*

Before every match, once the teams line up, FL pauses and the coin-toss scene from **your own** copy of
*International Superstar Soccer* (SNES) plays. Pick heads or tails with your pad (up/down, A).
The toss decides the match:

- **Kick-off:** the team that wins the kick-off in the scene kicks off in FL. In the 2nd half the other team kicks off.
- **Ends:** each team starts on the end shown in the scene; in the 2nd half they swap as usual.
- **Kits:** the two captains in the scene wear the shirt, shorts and socks colours of the FL match (home or away kit as FL chose it). Your team (player 1) stands on the left. If both shirts look too similar, the opponent wears its shorts colour, or white / near-black.

During the scene FL is muted and you hear the ROM's sound. The scene is shown in 4:3, centred, with black borders.
It runs inside FL (fullscreen or window); after it the game goes straight on to the kick-off.

## You need your own ROM (not included)

The mod contains **no** ROM and **no** data from a ROM (no graphics, palettes or sounds). It only works with
your own ROM files, and only with the **European (PAL)** releases. Other releases (e.g. USA) are ignored.

| Game | Expected file (name does not matter) | SHA-1 of the ROM |
|---|---|---|
| International Superstar Soccer (Europe) | `International Superstar Soccer (Europe).sfc` | `688fd46ee8fb2fcf0549031265a8998cd640e7b5` |

Put the ROM file either in its own folder (e.g. `roms`) or simply in the FL main folder – subfolders are found too:

    <FL 2027 folder>\roms\                (own folder; the FL folder is the one with FL_2027.exe)
    <FL 2027 folder>\                      (main folder)
    <FL 2027 folder>\any\sub\folder\     (up to 3 folder levels deep)

- `.sfc` / `.smc` files inside a ZIP work too. The file name does not matter: the ROM is recognised by its checksum (SHA-1, see the table). If a ROM is found more than once, the first valid one is used.
- At every FL start the mod looks there quietly in the background (about half a minute) until the ROM is set up. A ROM you add later is picked up by itself.
- **No ROM:** no scene, FL plays exactly as normal.
- Only *International Superstar Soccer* (Europe) is supported. Other games and releases (e.g. *ISS Deluxe*, USA versions) are ignored.
- ROM files and ZIPs are only read, never changed, unpacked or copied. Cached scene states are written only to `<FL 2027 folder>\FL27-Muenzwurf-Daten`.

## Install

1. Close the game and Sider. Unpack the whole ZIP (best inside your FL 2027 folder).
2. Double-click **INSTALL.bat**. It finds your FL folder (or asks for it), backs up `SiderAddons\sider.ini` as `sider.ini.cointoss-backup`,
   copies the mod files and adds the line `lua.module = "Muenzwurf.lua"` once. `sider.ini` is edited byte-exact (encoding, BOM and line endings are kept).
   Running it again changes nothing. No admin rights, no downloads, nothing outside your FL folder.
3. Put your ROM file into a `roms` folder or simply into the FL main folder (see above) and start FL as usual.

Manual install: copy `SiderAddons\modules\Muenzwurf.lua` and the folder `SiderAddons\content\muenzwurf\` into your FL folder's `SiderAddons`,
add `lua.module = "Muenzwurf.lua"` below the other `lua.module` lines in `sider.ini`, and make sure it contains `luajit.ext.enabled = 1` (FL default).

## Uninstall

Double-click **UNINSTALL.bat**. It removes the `sider.ini` line, the mod files and `FL27-Muenzwurf-Daten`, and keeps your `sider.ini` backup.
Your ROM files are not touched.
Manual: delete the line from `sider.ini` (this alone switches the mod off), then delete `Muenzwurf.lua`, the folder `content\muenzwurf` and `FL27-Muenzwurf-Daten`.

## Files

- `SiderAddons\modules\Muenzwurf.lua` – loads the DLL and passes on the teams and kit colours.
- `SiderAddons\content\muenzwurf\fl27_muenzwurf.dll` – pauses FL at the line-up and shows the scene.
- `SiderAddons\content\muenzwurf\muenzwurf-emu.exe` – small SNES emulator based on LakeSnes (MIT licence, see `LIZENZ-LakeSnes.txt`). Hooks via MinHook (BSD-2, see `LIZENZ-MinHook.txt`).
- `source\` – full source code of the DLL and the emulator helper, with the build script and a small patch for LakeSnes (`lakesnes-cgram-halten.patch`: keeps the kit colours fixed when the ROM rewrites its palette).

Made for SP Football Life 2027 v1.2 with the Sider that comes with it.

## Licence

MIT licence, see `LICENSE` (covers the mod's own files; LakeSnes and MinHook keep their own licences). No Konami, PES, SP Football Life
or Nintendo/ROM files are included. Please credit michaelm-afk and link the original download.
Developed with Claude Code (Anthropic).

---

# Münzwurf-Mod 1.0.0 (Kurzfassung)

Vor jedem Spiel hält FL bei der Aufstellung an, und die Münzwurf-Szene aus **deiner eigenen** ROM von *International Superstar Soccer* läuft.
Du wählst mit dem Pad Kopf oder Zahl (hoch/runter, A). Wer in der Szene den Anstoß gewinnt, stößt in FL an; in der 2. Halbzeit das andere Team.
Die Seiten stimmen mit der Szene überein. Die Kapitäne tragen die Trikotfarben der FL-Partie.

- **ROM nicht enthalten.** Nur die europäische Fassung (PAL) von *International Superstar Soccer* (Datei und Prüfsumme siehe Tabelle oben). *ISS Deluxe* und US-Fassungen werden ignoriert.
- Die ROM-Datei entweder in einen eigenen Ordner (z. B. `roms`) oder einfach in den FL-Hauptordner legen – Unterordner werden auch gefunden (bis 3 Ebenen tief), ZIP geht auch. Der Dateiname ist egal, erkannt wird die ROM an der Prüfsumme.
- Ohne ROM spielt FL ganz normal.
- Die ROM wird nur gelesen, nie verändert oder kopiert.
- **Installieren:** Spiel und Sider schließen, ZIP ganz entpacken, **INSTALL.bat** doppelklicken. Die `sider.ini` wird vorher gesichert und byte-genau bearbeitet.
- **Entfernen:** **UNINSTALL.bat** doppelklicken. Die ROM bleibt, wo sie ist.
- Lizenz: MIT (`LICENSE`).
