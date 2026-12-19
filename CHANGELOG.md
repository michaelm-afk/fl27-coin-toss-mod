# Changelog

## 1.0.0 (first public release)

* Coin-toss scene from your own European *International Superstar Soccer* ROM (SNES) before every match.
* Heads or tails with the pad; the result sets kick-off and ends in FL. In the 2nd half the other team kicks off.
* The captains in the scene wear the FL match kit colours (shirt, shorts, socks), steady in every frame; fallback colours if both shirts are too similar.
* ROM found automatically in a `roms` folder or in the FL main folder (also subfolders up to 3 levels and ZIPs), recognised by checksum; read only, never changed or copied.
* Only the European ISS ROM is supported; *ISS Deluxe* and other releases are ignored.
* No ROM: no scene, FL plays as normal.
* INSTALL.bat / UNINSTALL.bat: automatic install into the FL folder (sider.ini backup, byte-exact edit incl. BOM, line added once).
* Licence: MIT (file `LICENSE`).
