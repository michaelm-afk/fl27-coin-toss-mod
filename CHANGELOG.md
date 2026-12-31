# Changelog

## 1.1.1

* Fixed: after a goal, the team that conceded kicks off again, as in normal FL. Before, a goal in the 1st half was followed by a kick-off for the team the coin toss had chosen. The coin toss now only decides the kick-off at the start of each half (1st half: the coin, 2nd half: the other team). Extra time stays as FL sets it.
* The log `FL27-Muenzwurf-Daten\fl27-dll.jsonl` now notes every kick-off (`anstoss`: period, reason, team).

## 1.1.0

* Fixed: the coin toss no longer interrupts the walk-out. If the game is still showing the pre-match entrance (this happens in some match modes), the coin toss now waits until it has finished.
* Fixed: while the coin toss is on screen, your button presses no longer reach FL (pressing A or Start used to skip parts of the pre-match presentation).

## 1.0.0 (first public release)

* Coin-toss scene from your own European *International Superstar Soccer* ROM (SNES) before every match.
* Heads or tails with the pad; the result sets kick-off and ends in FL. In the 2nd half the other team kicks off.
* The captains in the scene wear the FL match kit colours (shirt, shorts, socks), steady in every frame; fallback colours if both shirts are too similar.
* ROM found automatically in a `roms` folder or in the FL main folder (also subfolders up to 3 levels and ZIPs), recognised by checksum; read only, never changed or copied.
* Only the European ISS ROM is supported; *ISS Deluxe* and other releases are ignored.
* No ROM: no scene, FL plays as normal.
* INSTALL.bat / UNINSTALL.bat: automatic install into the FL folder (sider.ini backup, byte-exact edit incl. BOM, line added once).
* Licence: MIT (file `LICENSE`).
