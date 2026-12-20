// fl27_muenzwurf.dll - FL27-Muenzwurf-Mod (FL_2027.exe 27.1.2).
// Nach dem Einlaufen, wenn FL den ersten Anstoss-Standard setzt (Teams stellen sich auf), haelt die DLL FL an.
// 1.0.1: Setzt FL den Anstoss schon waehrend des Einlaufs (manche Spielmodi), wartet die Szene bis zum Einlauf-Ende (Ablauf-Zustand >= 15);
// waehrend der Szene sieht FL keine Pad-Tasten (XInput-Schild, bis alle Pads losgelassen sind). Die DLL
// startet muenzwurf-emu.exe (LakeSnes, ROM des Nutzers) und zeigt dessen Bilder im FL-Fenster.
// Das Ergebnis bestimmt, wer anstoesst (2. Halbzeit das andere Team) und auf welcher Seite jedes Team beginnt.
// Enthaelt KEINE ROM-Daten. Ohne eingerichtete ROM bleibt FL unveraendert.
//
// Haken (je mit Pruefbytes, sonst bleibt alles aus):
//   0x1404f4ae0  Spielrichtung je Team (wird jedes Bild berechnet) -> bei Seitentausch Ergebnis umdrehen (Periode 0..8)
//   0x140a3bcf0  Standard vom Schiedsrichter ins Spielobjekt kopieren (Aufruf aus 0x1404223ef) -> Ereignis + Anstoss-Team
//   0x141fb4ad0  Ablauf-Zustand der Partie setzen (Byte +0x28) -> Einlauf-Ende erkennen
//   XInputGetState (xinput1_3/1_4/9_1_0, nur wenn geladen) -> Eingabe-Schild
//   IDXGISwapChain::Present  -> Szene anzeigen, solange sie laeuft (FL steht in dieser Zeit)
// Lua (Muenzwurf.lua) laedt die DLL und meldet die Team-IDs (Sider-Ereignis set_teams) ueber mw_teams().
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <xinput.h>
#include "MinHook.h"
#include "muenzwurf_protokoll.h"

static uintptr_t base;
static HMODULE selbst;
static wchar_t dllOrdner[MAX_PATH], datenOrdner[MAX_PATH], logPfad[MAX_PATH];
static CRITICAL_SECTION logSperre;

// ---------------------------------------------------------------- Protokoll (thread-sicher, eine JSON-Zeile je Ereignis)
static void note(const char* ev, const char* zusatz = nullptr) {
  EnterCriticalSection(&logSperre);
  FILE* f = _wfopen(logPfad, L"ab");
  if (f) { fprintf(f, "{\"t\":%llu,\"tid\":%lu,\"ev\":\"%s\"%s%s}\n", (unsigned long long)GetTickCount64(), GetCurrentThreadId(), ev, zusatz ? "," : "", zusatz ? zusatz : ""); fclose(f); }
  LeaveCriticalSection(&logSperre);
}
template <class T> static bool lese(uintptr_t p, T& v) { SIZE_T n = 0; return p > 0x10000 && ReadProcessMemory(GetCurrentProcess(), (void*)p, &v, sizeof v, &n) && n == sizeof v; }

// ---------------------------------------------------------------- Einstellungen
static char einstVersion[8] = "iss"; // seit 19.12. nur ISS (Deluxe gestrichen, Entscheidung Nutzertest 19.12.)
static int einstNachlaufMs = 1500; // nach der Szene schwarz, bis FL die Einlauf-Kamera beendet hat (Pad-Test 18.12.)
static int einstAn = 1, einstAuto = 0, einstVerzoegerung = 0, einstHoechstSek = 240;
static void einstellungen(void) {
  // 1) Launcher-Profil: <FL>\SiderAddons\content\fl27-launcher\settings-<profil>.ini, Schluessel muenzwurf.an
  wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); wchar_t* s = wcsrchr(exe, L'\\'); if (s) *s = 0;
  wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s\\SiderAddons\\content\\fl27-launcher\\aktives-profil.txt", exe);
  char profil[32] = "grossfeld"; FILE* f = _wfopen(p, L"rb");
  if (f) { if (fgets(profil, sizeof profil, f)) { for (char* c = profil; *c; c++) if (*c == '\r' || *c == '\n' || *c == ' ') *c = 0; } fclose(f); }
  swprintf(p, MAX_PATH, L"%s\\SiderAddons\\content\\fl27-launcher\\settings-%hs.ini", exe, profil);
  char z[512];
  if ((f = _wfopen(p, L"rb"))) { while (fgets(z, sizeof z, f)) { if (!strncmp(z, "muenzwurf.an=", 13)) einstAn = atoi(z + 13);
      } fclose(f); }
  // 2) eigene Datei neben der DLL (nur fuer Tests): auto=1, daten=PFAD, verzoegerung_ms=, hoechst_s=
  swprintf(p, MAX_PATH, L"%s\\muenzwurf.ini", dllOrdner);
  if ((f = _wfopen(p, L"rb"))) {
    while (fgets(z, sizeof z, f)) {
      for (char* c = z; *c; c++) if (*c == '\r' || *c == '\n') *c = 0;
      if (!strncmp(z, "auto=", 5)) einstAuto = atoi(z + 5);
      else if (!strncmp(z, "an=", 3)) einstAn = atoi(z + 3);
      else if (!strncmp(z, "verzoegerung_ms=", 16)) einstVerzoegerung = atoi(z + 16);
      else if (!strncmp(z, "hoechst_s=", 10)) einstHoechstSek = atoi(z + 10);
      else if (!strncmp(z, "nachlauf_ms=", 12)) einstNachlaufMs = atoi(z + 12);
      else if (!strncmp(z, "daten=", 6)) { MultiByteToWideChar(CP_UTF8, 0, z + 6, -1, datenOrdner, MAX_PATH); SetEnvironmentVariableW(L"FL27_MUENZWURF_DATEN", datenOrdner); }
    }
    fclose(f);
  }
  if (!datenOrdner[0]) swprintf(datenOrdner, MAX_PATH, L"%s\\FL27-Muenzwurf-Daten", exe); // nicht AppData (App-Container sehen dort andere Ordner)
  SetEnvironmentVariableW(L"FL27_MUENZWURF_DATEN", datenOrdner); // Helfer nutzt denselben Ordner
}
// Eingerichtet ist eine Version, wenn ihr Szenen-Stand im Datenordner liegt (der Helfer legt ihn beim Einrichten an).
static bool versionDa(const char* v) { wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s\\szene-%hs.state", datenOrdner, v); return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static bool romEingerichtet(void) { return versionDa("iss"); }
static bool alleEingerichtet(void) { return versionDa("iss"); }
// Nur ISS: eine schon eingerichtete Deluxe-ROM (szene-issd.state aus aelteren Staenden) wird nicht mehr benutzt.
static const char* versionWaehlen(void) { return versionDa("iss") ? "iss" : nullptr; }

// ---------------------------------------------------------------- Zustand je Partie
enum { Z_RUHE = 0, Z_HALTEN = 1, Z_LAEUFT = 2, Z_ENTSCHIEDEN = 3, Z_WARTET = 4 }; // WARTET: Anstoss steht, Einlauf laeuft noch
static volatile LONG zustand = Z_RUHE;
static volatile LONG ereignisErledigt = 0;
static volatile int tausch = 0;          // 1 = Seiten tauschen (Heim beginnt rechts)
static volatile int anstossH1 = -1;      // 0 Heim, 1 Gast, -1 = FL entscheidet
static volatile unsigned heimId, gastId; static volatile int teamsBekannt;
static unsigned char* volatile anstossQuelle; // Team-Byte des anstehenden Standards (Schiedsrichter-Objekt)
// 18.12. abends: FL kopiert den Anstoss der 1. Halbzeit nur EINMAL (beim Ereignis, vor der Szene) ins Spielobjekt (+0x1554, Team +0x1558;
// hintere Pufferkopie +0x2378). Darum muss das Ergebnis auch dort gesetzt werden, die Quelle allein greift erst bei der naechsten Kopie.
static unsigned char* volatile anstossZiel;
static volatile ULONGLONG ereignisZeit;
static volatile LONG logikWaehrendHalten = 0, anstossWaehrendHalten = 0;
static int letztePeriode = -1;
// Ablauf-Zustand der Partie (Byte +0x28, Haken 0x141fb4ad0): 14 = Einlauf/Praesentation, 15/16 = Einlauf vorbei, Anstoss folgt (Messung 19.12.)
static volatile int ablaufStand = -1, ablaufHaken = 0; static void* volatile ablaufObj;

static int anstossGemeldet[3];
static void ablaufZeilenZurueck(void);
static void neuePartie(void) { ereignisErledigt = 0; tausch = 0; anstossH1 = -1; zustand = Z_RUHE; anstossQuelle = nullptr; anstossZiel = nullptr; letztePeriode = -1;
  anstossGemeldet[0] = anstossGemeldet[1] = anstossGemeldet[2] = 0; ablaufZeilenZurueck(); note("partie_neu"); }

// Seite des Nutzers: Spieleinstellungen *(*(0x143705e10)+0x50)+0x3f308, +0x2d+Pad: 1 = Heim, 2 = Gast, 0 = keine
static int seiteVonPad0(void) {
  uintptr_t a = 0, b = 0; unsigned char s = 0;
  if (!lese(base + 0x3705e10, a) || !lese(a + 0x50, b) || !lese(b + 0x3f308 + 0x2d, s)) return -1;
  return s;
}

// ---------------------------------------------------------------- Haken: Spielrichtung
typedef int (*RichtungFn)(void*, void*, int);
static RichtungFn origRichtung;
static int hookRichtung(void* m, void* x, int team) {
  int r = origRichtung(m, x, team);
  int per = *(int*)((char*)m + 0x1168);
  if (team == 0) {
    if (letztePeriode != -1 && letztePeriode != 0 && per == 0) neuePartie();
    letztePeriode = per;
    if (zustand == Z_LAEUFT) InterlockedIncrement(&logikWaehrendHalten);
    if (zustand == Z_WARTET && per >= 1) { zustand = Z_ENTSCHIEDEN; note("warten_abgebrochen_spiel_laeuft"); }
  }
  if (tausch && per >= 0 && per <= 8) r = (int)(unsigned char)(signed char)(-(signed char)r);
  return r;
}

// ---------------------------------------------------------------- Haken: Standard kopieren (Ereignis + Anstoss)
typedef void (*KopierFn)(void*, void*);
static KopierFn origKopie;
static void szeneStarten(void);
static void hookKopie(void* ziel, void* quelle) {
  if ((uintptr_t)__builtin_return_address(0) == base + 0x4223f4 && quelle && ziel) {
    int* q = (int*)quelle; int per = *(int*)((char*)ziel - 0x1554 + 0x1168);
    if (q[0] == 1 && per == 0 && !ereignisErledigt) {
      ereignisErledigt = 1;
      if (einstAn && romEingerichtet()) { // ohne ROM still: FL spielt normal
        anstossQuelle = (unsigned char*)quelle + 4; anstossZiel = (unsigned char*)ziel + 4; ereignisZeit = GetTickCount64();
        char z[96]; snprintf(z, sizeof z, "\"team\":%d,\"seite_pad0\":%d", q[1] & 0xff, seiteVonPad0()); note("ereignis_aufstellung", z);
        if (ablaufHaken && ablaufStand >= 0 && ablaufStand < 15) { zustand = Z_WARTET; char w[48]; snprintf(w, sizeof w, "\"ablauf\":%d", ablaufStand); note("szene_wartet_auf_einlauf_ende", w); }
        else szeneStarten();
      }
    }
    if (q[0] == 1 && zustand == Z_LAEUFT) InterlockedIncrement(&anstossWaehrendHalten);
    int a = anstossH1;
    if (q[0] == 1 && per <= 2 && a >= 0) { // Anstoss: 1. Halbzeit laut Wurf, 2. Halbzeit das andere Team
      int soll = per <= 1 ? a : 1 - a, ist = q[1] & 0xff;
      if ((ist == 0 || ist == 1) && ist != soll) {
        ((unsigned char*)quelle)[4] = (unsigned char)soll;
        if (!anstossGemeldet[per]) { anstossGemeldet[per] = 1; char z[64]; snprintf(z, sizeof z, "\"periode\":%d,\"team\":%d,\"statt\":%d", per, soll, ist); note("anstoss_gesetzt", z); }
      }
    }
  }
  origKopie(ziel, quelle);
}

// ---------------------------------------------------------------- Haken: Ablauf-Zustand (0x141fb4ad0 setzt Byte +0x28 eines Ablauf-Objekts)
// Diagnose 19.12. abends: In manchen Spielmodi kam der Anstoss-Standard schon mitten im Einlauf -> Szene brach den Einlauf ab.
typedef void (*ZustandFn)(void*, unsigned char);
static ZustandFn origZustand;
static volatile LONG ablaufZeilen = 0;
#ifdef MW_BILDABZUG
static volatile LONG abzugAuto = 0; static char abzugAutoName[64];
#endif
static void hookZustand(void* o, unsigned char neu) {
  unsigned char alt = *((unsigned char*)o + 0x28);
  origZustand(o, neu);
  unsigned char jetzt = *((unsigned char*)o + 0x28);
  ablaufStand = jetzt; if (jetzt == 14) ablaufObj = o;
  if (zustand == Z_WARTET && jetzt >= 15 && jetzt != 0x15) { note("einlauf_ende"); szeneStarten(); }
  if (alt != jetzt && ablaufZeilen < 600) {
    LONG n = InterlockedIncrement(&ablaufZeilen);
    char z[160]; snprintf(z, sizeof z, "\"obj\":\"%llx\",\"alt\":%d,\"neu\":%d,\"aufrufer\":\"%llx\",\"periode\":%d,\"mw\":%ld", (unsigned long long)(uintptr_t)o, alt, jetzt,
      (unsigned long long)((uintptr_t)__builtin_return_address(0) - base), letztePeriode, zustand);
    note("ablauf", z);
#ifdef MW_BILDABZUG
    if (!abzugAuto) { snprintf(abzugAutoName, sizeof abzugAutoName, "a%03ld-%02x-%02x", n, alt, jetzt); abzugAuto = 1; }
#endif
  }
}

static void ablaufZeilenZurueck(void) { ablaufZeilen = 0; }
// ---------------------------------------------------------------- Eingabe-Schild (XInput)
// Waehrend der Szene darf FL die Pad-Tasten nicht sehen (sonst ueberspringt A/Start den Einlauf oder spielt nach der Szene einen Pass).
// 1 = Szene laeuft, 2 = nach der Szene, bis alle Pads losgelassen sind (hoechstens 5 s).
typedef DWORD (WINAPI* XGetFn)(DWORD, XINPUT_STATE*);
static XGetFn origXGet[3];
static volatile LONG schild = 0, schildGesperrt = 0; static volatile ULONGLONG schildBis, neutralSeit;
static bool padNeutral(const XINPUT_GAMEPAD& g) {
  return !g.wButtons && g.bLeftTrigger < 30 && g.bRightTrigger < 30 && abs(g.sThumbLX) < 8000 && abs(g.sThumbLY) < 8000 && abs(g.sThumbRX) < 8000 && abs(g.sThumbRY) < 8000;
}
static DWORD schildPruefen(DWORD r, XINPUT_STATE* s) {
  LONG a = schild; if (!a || r != ERROR_SUCCESS || !s) return r;
  ULONGLONG t = GetTickCount64();
  if (a == 2) {
    if (t > schildBis) { schild = 0; return r; }
    if (padNeutral(s->Gamepad)) { if (!neutralSeit) neutralSeit = t; else if (t - neutralSeit >= 300) { schild = 0; return r; } }
    else neutralSeit = 0;
  }
  memset(&s->Gamepad, 0, sizeof s->Gamepad); InterlockedIncrement(&schildGesperrt);
  return r;
}
static DWORD WINAPI xget0(DWORD i, XINPUT_STATE* s) { return schildPruefen(origXGet[0](i, s), s); }
static DWORD WINAPI xget1(DWORD i, XINPUT_STATE* s) { return schildPruefen(origXGet[1](i, s), s); }
static DWORD WINAPI xget2(DWORD i, XINPUT_STATE* s) { return schildPruefen(origXGet[2](i, s), s); }
static int schildEinrichten(void) {
  static const wchar_t* namen[3] = {L"xinput1_3.dll", L"xinput1_4.dll", L"xinput9_1_0.dll"};
  void* ziele[3] = {(void*)xget0, (void*)xget1, (void*)xget2}; int n = 0;
  for (int i = 0; i < 3; i++) {
    HMODULE m = GetModuleHandleW(namen[i]); if (!m) continue;
    void* f = (void*)GetProcAddress(m, "XInputGetState"); if (!f) continue;
    if (MH_CreateHook(f, ziele[i], (void**)&origXGet[i]) == MH_OK) n++;
  }
  return n;
}

// ---------------------------------------------------------------- Hilfsprogramm
// Der Helfer startet, sobald die Teams feststehen (mw_teams), bereitet beide Reihenfolgen vor und wartet.
// Beim Ereignis gibt die DLL das Startzeichen (reserviert[0]: 1 = Heim ist 1P, 2 = Gast ist 1P; [2] = automatisch).
static HANDLE helferProzess;
static int spieler1Team = 0; // FL-Team (0 Heim, 1 Gast), das in der Szene "1P" ist
static volatile int losWert = 0, losAuto = 0;
// Trikotfarben der Partie (Sider set_kits ueber Lua): 0xRRGGBB, -1 = fehlt. [0..2] Heim Trikot/Hose/Stutzen, [3..5] Gast.
static volatile int farben[6] = {-1, -1, -1, -1, -1, -1}, farbenDa = 0;
static void helferBeenden(void) {
  if (!helferProzess) return;
  HANDLE m = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, MW_MAP_NAME);
  if (m) { MwGeteilt* g = (MwGeteilt*)MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MwGeteilt)); if (g) { g->abbrechen = 1; UnmapViewOfFile(g); } CloseHandle(m); }
  if (WaitForSingleObject(helferProzess, 2000) != WAIT_OBJECT_0) TerminateProcess(helferProzess, 99);
  CloseHandle(helferProzess); helferProzess = nullptr; note("helfer_beendet");
}
static volatile LONG romSucheLaeuft = 0;
// Ohne eingerichtete ROM: bei jedem FL-Start still suchen (<FL>\roms und eine Ebene darueber, Unterordner, ZIP).
// Wer die ROM spaeter in den Ordner legt, bekommt den Muenzwurf ohne weiteren Schritt. Nur eine Log-Zeile.
static DWORD WINAPI romSucheThread(void*) {
  wchar_t fl[MAX_PATH]; GetModuleFileNameW(nullptr, fl, MAX_PATH); wchar_t* s = wcsrchr(fl, L'\\'); if (s) *s = 0;
  wchar_t exe[MAX_PATH], cmd[MAX_PATH * 3]; swprintf(exe, MAX_PATH, L"%s\\muenzwurf-emu.exe", dllOrdner);
  swprintf(cmd, sizeof cmd / sizeof cmd[0], L"\"%s\" suchen \"%s\"", exe, fl);
  STARTUPINFOW si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si; memset(&pi, 0, sizeof pi);
  DWORD rc = 999;
  if (CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, dllOrdner, &si, &pi)) {
    CloseHandle(pi.hThread);
    if (WaitForSingleObject(pi.hProcess, 300000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 98);
    GetExitCodeProcess(pi.hProcess, &rc); CloseHandle(pi.hProcess);
  }
  char z[96]; snprintf(z, sizeof z, "\"rc\":%lu,\"eingerichtet\":%d,\"iss\":%d", rc, (int)romEingerichtet(), (int)versionDa("iss")); note(romEingerichtet() ? "rom_gefunden_eingerichtet" : "keine_rom_gefunden_muenzwurf_aus", z);
  romSucheLaeuft = 0; return 0;
}
static bool helferStarten(void) {
  if (!einstAn) { note("aus_laut_einstellung"); return false; }
  if (!romEingerichtet()) { return false; } // still: die Startsuche hat die eine Log-Zeile geschrieben
  helferBeenden();
  wchar_t cmd[MAX_PATH * 2 + 160], exe[MAX_PATH], rom[24] = L"", teams[48] = L"";
  swprintf(exe, MAX_PATH, L"%s\\muenzwurf-emu.exe", dllOrdner);
  const char* v = versionWaehlen(); if (!v) return false;
  swprintf(rom, 24, L" --rom %hs", v);
  // Seit 18.12. spaet: festes ROM-Teampaar, Trikotfarben statt Laender-Tabelle -> keine --teams mehr
  swprintf(cmd, sizeof cmd / sizeof cmd[0], L"\"%s\" szene --warten --eltern %lu%s%s", exe, GetCurrentProcessId(), rom, teams);
  STARTUPINFOW si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si; memset(&pi, 0, sizeof pi);
  if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dllOrdner, &si, &pi)) {
    char z[64]; snprintf(z, sizeof z, "\"fehler\":%lu", GetLastError()); note("helfer_start_fehlgeschlagen", z); return false;
  }
  CloseHandle(pi.hThread); helferProzess = pi.hProcess;
  char z[128]; snprintf(z, sizeof z, "\"heim\":%u,\"gast\":%u,\"teams\":%d,\"version\":\"%s\"", heimId, gastId, (int)teamsBekannt, "iss"); note("helfer_gestartet", z);
  return true;
}
static void szeneStarten(void) {
  if (!einstAn || !romEingerichtet()) { if (!einstAn) note("aus_laut_einstellung"); return; }
  if ((!helferProzess || WaitForSingleObject(helferProzess, 0) == WAIT_OBJECT_0) && !helferStarten()) return;
  int seite = seiteVonPad0(); int mensch = (seite == 1 || seite == 2);
  spieler1Team = seite == 2 ? 1 : 0; losWert = spieler1Team ? 2 : 1; losAuto = (!mensch || einstAuto);
  char z[96]; snprintf(z, sizeof z, "\"seite_pad0\":%d,\"mensch\":%d,\"spieler1\":%d,\"auto\":%d", seite, mensch, spieler1Team, (int)losAuto);
  note("szene_angefordert", z);
  zustand = Z_HALTEN;
}
static void ergebnisAnwenden(const MwErgebnis& e) {
  int linksTeam = e.links == 1 ? spieler1Team : 1 - spieler1Team;     // FL: Heim beginnt normal links
  int anst = e.anstoss == 1 ? spieler1Team : 1 - spieler1Team;
  tausch = (linksTeam == 1); anstossH1 = anst;
  unsigned char* q = anstossQuelle; if (q && (*q == 0 || *q == 1)) *q = (unsigned char)anst; // anstehender Standard (naechste Kopie)
  int zielVorher = -1, hintenVorher = -1;
  unsigned char* zl = anstossZiel;
  if (zl) { // aktiver Standard im Spielobjekt (schon kopiert) und seine hintere Pufferkopie, nur wenn dort ein Anstoss (Art 1) steht
    int* art = (int*)(zl - 4); unsigned char* hinten = zl + 0x2378; int* artHinten = (int*)(hinten - 4);
    if (*art == 1 && (*zl == 0 || *zl == 1)) { zielVorher = *zl; *zl = (unsigned char)anst; }
    if (*artHinten == 1 && (*hinten == 0 || *hinten == 1)) { hintenVorher = *hinten; *hinten = (unsigned char)anst; }
  }
  int mz = (e.wahl == 0 || e.wahl == 1) ? (e.gewinner == 1 ? e.wahl : 1 - e.wahl) : -1; // tatsaechliche Muenzseite
  char z[300]; snprintf(z, sizeof z, "\"muenze\":\"%s\",\"wahl\":%d,\"gewinner\":%d,\"anstoss\":%d,\"links\":%d,\"heim_links\":%d,\"anstoss_fl\":%d,\"quelle\":%d,\"ziel_vorher\":%d,\"hinten_vorher\":%d", mz == 0 ? "kopf" : mz == 1 ? "zahl" : "?", e.wahl, e.gewinner, e.anstoss, e.links, !tausch, anst, e.quelle, zielVorher, hintenVorher);
  note("ergebnis_angewendet", z);
}

// ---------------------------------------------------------------- Anzeige im FL-Fenster (Present)
typedef HRESULT(STDMETHODCALLTYPE* PresentFn)(IDXGISwapChain*, UINT, UINT);
static PresentFn origPresent;
static uint8_t* skaliert; static int skBreite, skHoehe, skX, skY;
// Sichtbarer Teil des Backbuffers: Fensterinhalt geschnitten mit dem Arbeitsbereich des Bildschirms
// (Fenstermodus groesser als der Bildschirm oder unter der Taskleiste: Pad-Test 18.12. war unten abgeschnitten).
static void sichtbarerBereich(HWND f, int bbB, int bbH, int* x, int* y, int* b, int* h) {
  *x = 0; *y = 0; *b = bbB; *h = bbH;
  RECT c; POINT o = {0, 0};
  if (!f || !GetClientRect(f, &c) || c.right <= 0 || c.bottom <= 0 || !ClientToScreen(f, &o)) return;
  MONITORINFO mi; mi.cbSize = sizeof mi; if (!GetMonitorInfoW(MonitorFromWindow(f, MONITOR_DEFAULTTONEAREST), &mi)) return;
  RECT bild = {o.x, o.y, o.x + c.right, o.y + c.bottom};
  bool vollbild = bild.left <= mi.rcMonitor.left && bild.top <= mi.rcMonitor.top && bild.right >= mi.rcMonitor.right && bild.bottom >= mi.rcMonitor.bottom;
  RECT grenze = vollbild ? mi.rcMonitor : mi.rcWork, s;
  if (!IntersectRect(&s, &bild, &grenze)) return;
  double fx = (double)bbB / c.right, fy = (double)bbH / c.bottom;
  *x = (int)((s.left - bild.left) * fx); *y = (int)((s.top - bild.top) * fy);
  *b = (int)((s.right - s.left) * fx); *h = (int)((s.bottom - s.top) * fy);
  if (*x < 0) *x = 0; if (*y < 0) *y = 0; if (*x + *b > bbB) *b = bbB - *x; if (*y + *h > bbH) *h = bbH - *y;
}

static bool bildUmrechnen(const uint8_t* bgra, DXGI_FORMAT fmt, int) {
  bool rgba = (fmt == DXGI_FORMAT_R8G8B8A8_UNORM || fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || fmt == DXGI_FORMAT_R8G8B8A8_TYPELESS);
  bool r10 = (fmt == DXGI_FORMAT_R10G10B10A2_UNORM || fmt == DXGI_FORMAT_R10G10B10A2_TYPELESS);
  bool bg = (fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || fmt == DXGI_FORMAT_B8G8R8A8_TYPELESS);
  if (!rgba && !r10 && !bg) return false;
  for (int y = 0; y < skHoehe; y++) {
    const uint8_t* zeile = bgra + (y * MW_HOEHE / skHoehe) * MW_BREITE * 4; uint32_t* ziel = (uint32_t*)(skaliert + (size_t)y * skBreite * 4);
    for (int x = 0; x < skBreite; x++) {
      const uint8_t* p = zeile + (x * MW_BREITE / skBreite) * 4; uint32_t b = p[0], g = p[1], r = p[2];
      if (bg) ziel[x] = 0xff000000u | (r << 16) | (g << 8) | b;
      else if (rgba) ziel[x] = 0xff000000u | (b << 16) | (g << 8) | r;
      else ziel[x] = 0xc0000000u | ((b * 1023 / 255) << 20) | ((g * 1023 / 255) << 10) | (r * 1023 / 255);
    }
  }
  return true;
}

// ---------------------------------------------------------------- FL-Ton waehrend der Szene stumm (Windows-Mixer, nur eigene Sitzungen)
// Stadion, Kommentar und Musik laufen ueber die Audio-Sitzungen dieses Prozesses; der Helfer spielt den ROM-Ton im eigenen Prozess.
static ISimpleAudioVolume* stummGeschaltet[16]; static int stummN;
static void flTonStumm(bool stumm) {
  if (!stumm) { for (int i = 0; i < stummN; i++) { stummGeschaltet[i]->SetMute(FALSE, nullptr); stummGeschaltet[i]->Release(); }
    char z[32]; snprintf(z, sizeof z, "\"sitzungen\":%d", stummN); note("fl_ton_wieder_an", z); stummN = 0; return; }
  HRESULT ci = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  IMMDeviceEnumerator* en = nullptr; IMMDeviceCollection* geraete = nullptr; UINT nG = 0; int gesehen = 0;
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) && en &&
      SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &geraete)) && geraete && SUCCEEDED(geraete->GetCount(&nG))) {
    for (UINT gi = 0; gi < nG; gi++) {
      IMMDevice* g = nullptr; IAudioSessionManager2* sm = nullptr; IAudioSessionEnumerator* se = nullptr; int nS = 0;
      if (SUCCEEDED(geraete->Item(gi, &g)) && g && SUCCEEDED(g->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&sm)) && sm &&
          SUCCEEDED(sm->GetSessionEnumerator(&se)) && se && SUCCEEDED(se->GetCount(&nS))) {
        for (int si = 0; si < nS; si++) {
          IAudioSessionControl* c = nullptr; IAudioSessionControl2* c2 = nullptr; DWORD pid = 0;
          if (SUCCEEDED(se->GetSession(si, &c)) && c && SUCCEEDED(c->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&c2)) && c2 &&
              SUCCEEDED(c2->GetProcessId(&pid)) && pid == GetCurrentProcessId()) {
            gesehen++; ISimpleAudioVolume* v = nullptr; BOOL schon = FALSE;
            if (SUCCEEDED(c->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&v)) && v) {
              if (SUCCEEDED(v->GetMute(&schon)) && !schon && stummN < 16 && SUCCEEDED(v->SetMute(TRUE, nullptr))) stummGeschaltet[stummN++] = v; else v->Release();
            }
          }
          if (c2) c2->Release(); if (c) c->Release();
        }
      }
      if (se) se->Release(); if (sm) sm->Release(); if (g) g->Release();
    }
  }
  if (geraete) geraete->Release(); if (en) en->Release();
  if (ci == S_OK || ci == S_FALSE) CoUninitialize();
  char z[64]; snprintf(z, sizeof z, "\"sitzungen\":%d,\"stumm\":%d", gesehen, stummN); note("fl_ton_stumm", z);
}

static void halten(IDXGISwapChain* sc) {
  ULONGLONG t0 = GetTickCount64(); note("halten_beginn");
  flTonStumm(true);
  ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; ID3D11Texture2D* bb = nullptr; ID3D11Texture2D* tex = nullptr; ID3D11RenderTargetView* rtv = nullptr;
  HANDLE map = nullptr; MwGeteilt* g = nullptr; bool anzeigen = false; int s = 1; D3D11_TEXTURE2D_DESC d; memset(&d, 0, sizeof d);
  DXGI_SWAP_CHAIN_DESC scd; memset(&scd, 0, sizeof scd); sc->GetDesc(&scd);
  HWND fenster = scd.OutputWindow; bool eigenerThread = fenster && GetWindowThreadProcessId(fenster, nullptr) == GetCurrentThreadId();
  if (SUCCEEDED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&dev)) && dev) {
    dev->GetImmediateContext(&ctx);
    if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb) {
      bb->GetDesc(&d);
      int vx, vy, vb, vh; sichtbarerBereich(fenster, (int)d.Width, (int)d.Height, &vx, &vy, &vb, &vh);
      // Ganzes SNES-Bild im Seitenverhaeltnis 4:3 (wie am Roehren-TV, Muenzen rund), so gross wie moeglich, mittig, schwarzer Rand.
      int hoch = (int)(0.97 * vh), breit = hoch * 4 / 3;
      if (breit > (int)(0.97 * vb)) { breit = (int)(0.97 * vb); hoch = breit * 3 / 4; }
      if (hoch < MW_HOEHE) { hoch = MW_HOEHE; breit = MW_HOEHE * 4 / 3; }
      s = hoch / MW_HOEHE; skBreite = breit; skHoehe = hoch;
      if (skBreite > (int)d.Width) skBreite = d.Width; if (skHoehe > (int)d.Height) skHoehe = d.Height;
      skX = vx + (vb - skBreite) / 2; skY = vy + (vh - skHoehe) / 2; if (skX < 0) skX = 0; if (skY < 0) skY = 0;
      if (skX + skBreite > (int)d.Width) skX = d.Width - skBreite; if (skY + skHoehe > (int)d.Height) skY = d.Height - skHoehe;
      { char z[160]; snprintf(z, sizeof z, "\"sicht_x\":%d,\"sicht_y\":%d,\"sicht_b\":%d,\"sicht_h\":%d,\"bild_b\":%d,\"bild_h\":%d", vx, vy, vb, vh, skBreite, skHoehe); note("sichtbereich", z); }
      D3D11_TEXTURE2D_DESC td = d; td.Width = skBreite; td.Height = skHoehe; td.MipLevels = 1; td.ArraySize = 1; td.SampleDesc.Count = 1; td.SampleDesc.Quality = 0;
      td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = 0; td.CPUAccessFlags = 0; td.MiscFlags = 0;
      skaliert = (uint8_t*)realloc(skaliert, (size_t)skBreite * skHoehe * 4);
      anzeigen = d.SampleDesc.Count == 1 && skaliert && SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &tex)) && SUCCEEDED(dev->CreateRenderTargetView(bb, nullptr, &rtv));
    }
  }
  { char z[200]; snprintf(z, sizeof z, "\"breite\":%u,\"hoehe\":%u,\"format\":%d,\"msaa\":%u,\"faktor\":%d,\"anzeige\":%d,\"fenster_thread\":%d", d.Width, d.Height, (int)d.Format, d.SampleDesc.Count, s, anzeigen, eigenerThread); note("anzeige", z); }
  uint32_t letzteFolge = 0; static uint8_t bild[MW_BILD_BYTES]; int ende = 0; int bilderGezeigt = 0;
  for (;;) {
    ULONGLONG jetzt = GetTickCount64();
    if (eigenerThread) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); ende = 9; break; } TranslateMessage(&m); DispatchMessageW(&m); } }
    if (ende) break;
    if (!g) {
      map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, MW_MAP_NAME);
      if (map) { g = (MwGeteilt*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MwGeteilt)); if (g && g->magic != MW_MAGIC) { UnmapViewOfFile(g); g = nullptr; } if (!g) { CloseHandle(map); map = nullptr; } }
      if (!g && (jetzt - t0 > 10000 || !helferProzess || WaitForSingleObject(helferProzess, 0) == WAIT_OBJECT_0)) { ende = 2; break; }
    }
    if (g) {
      g->dll_herzschlag = (uint32_t)jetzt;
      volatile uint32_t* r = (volatile uint32_t*)g->reserviert;
      if (!r[0]) { if (r[1] == 1) { r[2] = (uint32_t)losAuto;
          // Farben vor dem Startzeichen: reserviert[4..9] = Heim T/H/S, Gast T/H/S; [3] = 1 gueltig
          for (int i = 0; i < 6; i++) r[4 + i] = (uint32_t)farben[i]; r[3] = (uint32_t)farbenDa; MemoryBarrier();
          r[0] = (uint32_t)losWert; note("startzeichen"); }
                   else if (jetzt - t0 > 25000) { note("helfer_nicht_bereit"); g->abbrechen = 1; ende = 6; } }
      int zs = g->zustand;
      if (zs == MW_FERTIG) { MwErgebnis e = g->ergebnis; ergebnisAnwenden(e); ende = 1; }
      else if (zs == MW_FEHLER) { char z[48]; snprintf(z, sizeof z, "\"fehler\":%d", g->fehler); note("helfer_fehler", z); ende = 3; }
      else if (g->herzschlag && (uint32_t)GetTickCount() - g->herzschlag > (zs == MW_LAEUFT ? 5000u : 15000u)) { note("helfer_haengt"); g->abbrechen = 1; ende = 4; }
      else if (jetzt - t0 > (ULONGLONG)einstHoechstSek * 1000) { note("zeit_abgelaufen"); g->abbrechen = 1; ende = 5; }
      if (anzeigen && zs == MW_LAEUFT) {
        uint32_t f1 = g->bildfolge;
        if (!(f1 & 1) && f1 != letzteFolge) { memcpy(bild, (const void*)g->bild, MW_BILD_BYTES); if (g->bildfolge == f1) { letzteFolge = f1; bilderGezeigt++;
          if (bildUmrechnen(bild, d.Format, s)) ctx->UpdateSubresource(tex, 0, nullptr, skaliert, skBreite * 4, 0); else anzeigen = false; } }
      }
    }
    if (ende) break;
    if (anzeigen) {
      const float schwarz[4] = {0, 0, 0, 1}; ctx->ClearRenderTargetView(rtv, schwarz);
      if (letzteFolge) ctx->CopySubresourceRegion(bb, 0, skX, skY, 0, tex, 0, nullptr);
    }
    HRESULT hr = origPresent(sc, 1, 0);
    if (hr == DXGI_STATUS_OCCLUDED) Sleep(16); // minimiert/verdeckt: Present kehrt sofort zurueck
    if (FAILED(hr)) { char z[48]; snprintf(z, sizeof z, "\"hr\":%ld", (long)hr); note("present_fehler", z); Sleep(15); }
  }
  { char z[200]; snprintf(z, sizeof z, "\"ende\":%d,\"dauer_ms\":%llu,\"bilder\":%d,\"logik_bilder\":%ld,\"anstoss_kopien\":%ld,\"pad_gesperrt\":%ld", ende, (unsigned long long)(GetTickCount64() - t0), bilderGezeigt, logikWaehrendHalten, anstossWaehrendHalten, schildGesperrt); note("halten_ende", z); }
  if (g) UnmapViewOfFile(g); if (map) CloseHandle(map);
  if (rtv) rtv->Release(); if (tex) tex->Release(); if (bb) bb->Release(); if (ctx) ctx->Release(); if (dev) dev->Release();
  if (helferProzess) { WaitForSingleObject(helferProzess, 3000); CloseHandle(helferProzess); helferProzess = nullptr; }
}
// Nach der Szene: FL zeigt noch etwa 1,2 s die Einlauf-Kamera (der Haltepunkt liegt kurz vor der Aufstellung).
// Diese Bilder schwarz ueberdecken, FL-Ton erst danach wieder an -> es geht sichtbar direkt mit der Aufstellung zum Anstoss weiter.
static volatile ULONGLONG schwarzBis; static volatile int schwarzAktiv; static int schwarzBilder;
static void schwarzMalen(IDXGISwapChain* sc) {
  ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; ID3D11Texture2D* bb = nullptr; ID3D11RenderTargetView* rtv = nullptr;
  if (SUCCEEDED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&dev)) && dev && SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb &&
      SUCCEEDED(dev->CreateRenderTargetView(bb, nullptr, &rtv)) && rtv) {
    dev->GetImmediateContext(&ctx); const float schwarz[4] = {0, 0, 0, 1}; ctx->ClearRenderTargetView(rtv, schwarz); schwarzBilder++;
  }
  if (rtv) rtv->Release(); if (ctx) ctx->Release(); if (bb) bb->Release(); if (dev) dev->Release();
}
#ifdef MW_BILDABZUG
// Nur Test-Build (nie im Paket): <Daten>\bild-anfordern.txt mit einem Namen -> naechstes Bild als <Daten>\bilder\NAME.bmp (halbe Groesse).
static ULONGLONG abzugGeprueft;
static void bildabzug(IDXGISwapChain* sc) {
  ULONGLONG t = GetTickCount64(); if (t - abzugGeprueft < 250) return; abzugGeprueft = t;
  wchar_t anf[MAX_PATH]; swprintf(anf, MAX_PATH, L"%s\\bild-anfordern.txt", datenOrdner);
  char name[64] = "bild"; static ULONGLONG letzterTakt; static int taktN;
  if (abzugAuto) { strcpy(name, abzugAutoName); abzugAuto = 0; }
  else if (letztePeriode == 0 && t - letzterTakt >= 3000) { letzterTakt = t; snprintf(name, sizeof name, "t%04d-mw%ld", ++taktN, zustand); }
  else { FILE* f = _wfopen(anf, L"rb"); if (!f) return; if (fgets(name, sizeof name, f)) name[strcspn(name, "\r\n ")] = 0; fclose(f); DeleteFileW(anf); }
  ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; ID3D11Texture2D* bb = nullptr; ID3D11Texture2D* st = nullptr;
  if (SUCCEEDED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&dev)) && dev && SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) && bb) {
    dev->GetImmediateContext(&ctx); D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
    D3D11_TEXTURE2D_DESC s = d; s.Usage = D3D11_USAGE_STAGING; s.BindFlags = 0; s.CPUAccessFlags = D3D11_CPU_ACCESS_READ; s.MiscFlags = 0; s.SampleDesc.Count = 1; s.SampleDesc.Quality = 0; s.MipLevels = 1; s.ArraySize = 1;
    int bgr = d.Format == DXGI_FORMAT_B8G8R8A8_UNORM || d.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, rgb = d.Format == DXGI_FORMAT_R8G8B8A8_UNORM || d.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    int r10 = d.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    D3D11_MAPPED_SUBRESOURCE m;
    if ((bgr || rgb || r10) && d.SampleDesc.Count == 1 && SUCCEEDED(dev->CreateTexture2D(&s, nullptr, &st)) && st) {
      ctx->CopyResource(st, bb);
      if (SUCCEEDED(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
        int w = (int)d.Width / 2, h = (int)d.Height / 2; wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s\\bilder", datenOrdner); CreateDirectoryW(p, nullptr);
        swprintf(p, MAX_PATH, L"%s\\bilder\\%hs.bmp", datenOrdner, name); FILE* o = _wfopen(p, L"wb");
        if (o) { uint32_t gr = 54 + (uint32_t)w * h * 4; uint8_t k[54] = {'B', 'M'}; memcpy(k + 2, &gr, 4); k[10] = 54; k[14] = 40; int32_t hh = -h;
          memcpy(k + 18, &w, 4); memcpy(k + 22, &hh, 4); k[26] = 1; k[28] = 32; fwrite(k, 1, 54, o);
          uint8_t* z = (uint8_t*)malloc((size_t)w * 4);
          for (int y = 0; y < h; y++) { const uint8_t* q = (const uint8_t*)m.pData + (size_t)(y * 2) * m.RowPitch;
            for (int x = 0; x < w; x++) { uint32_t v; memcpy(&v, q + (size_t)x * 8, 4); uint8_t R, G, B;
              if (r10) { R = (uint8_t)((v & 1023) >> 2); G = (uint8_t)(((v >> 10) & 1023) >> 2); B = (uint8_t)(((v >> 20) & 1023) >> 2); }
              else if (rgb) { R = (uint8_t)v; G = (uint8_t)(v >> 8); B = (uint8_t)(v >> 16); } else { B = (uint8_t)v; G = (uint8_t)(v >> 8); R = (uint8_t)(v >> 16); }
              z[x * 4] = B; z[x * 4 + 1] = G; z[x * 4 + 2] = R; z[x * 4 + 3] = 255; }
            fwrite(z, 1, (size_t)w * 4, o); }
          free(z); fclose(o); }
        ctx->Unmap(st, 0);
        char zz[120]; snprintf(zz, sizeof zz, "\"name\":\"%s\",\"format\":%d,\"breite\":%u", name, (int)d.Format, d.Width); note("bildabzug", zz);
      }
    } else { char zz[64]; snprintf(zz, sizeof zz, "\"format\":%d", (int)d.Format); note("bildabzug_format_unbekannt", zz); }
  }
  if (st) st->Release(); if (bb) bb->Release(); if (ctx) ctx->Release(); if (dev) dev->Release();
}
#endif
static HRESULT STDMETHODCALLTYPE hookPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
  // Absicherung: Szene wartet auf das Einlauf-Ende, auch falls FL den Ablauf-Zustand ohne den Haken weiterschaltet (nur ein Byte lesen)
  if (zustand == Z_WARTET && ablaufObj) { unsigned char s = 0; if (lese((uintptr_t)ablaufObj + 0x28, s) && s >= 15 && s != 0x15) { ablaufStand = s; note("einlauf_ende_bild"); szeneStarten(); } }
#ifdef MW_BILDABZUG
  bildabzug(sc);
#endif
  if (zustand == Z_HALTEN && GetTickCount64() - ereignisZeit >= (ULONGLONG)einstVerzoegerung) {
    schild = 1; neutralSeit = 0; zustand = Z_LAEUFT; halten(sc); zustand = Z_ENTSCHIEDEN;
    schildBis = GetTickCount64() + 5000; neutralSeit = 0; schild = 2;
    schwarzBis = GetTickCount64() + (ULONGLONG)einstNachlaufMs; schwarzAktiv = 1; schwarzBilder = 0;
  }
  if (schwarzAktiv) {
    if (GetTickCount64() < schwarzBis) schwarzMalen(sc);
    else { schwarzAktiv = 0; flTonStumm(false); char z[48]; snprintf(z, sizeof z, "\"schwarz_bilder\":%d", schwarzBilder); note("nachlauf_ende", z); }
  }
  return origPresent(sc, sync, flags);
}

// ---------------------------------------------------------------- Einrichten
static bool bytesPassen(uintptr_t a, const unsigned char* b, size_t n) { return !memcmp((const void*)a, b, n); }
static void* presentAdresse(void) {
  WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = DefWindowProcW; wc.hInstance = selbst; wc.lpszClassName = L"FL27MwDummy"; RegisterClassW(&wc);
  HWND h = CreateWindowW(L"FL27MwDummy", L"", WS_OVERLAPPED, 0, 0, 8, 8, nullptr, nullptr, selbst, nullptr);
  DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof sd); sd.BufferCount = 1; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = h; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.BufferDesc.Width = 8; sd.BufferDesc.Height = 8;
  IDXGISwapChain* sc = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; void* p = nullptr;
  if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx)) && sc)
    p = (*(void***)sc)[8];
  if (sc) sc->Release(); if (ctx) ctx->Release(); if (dev) dev->Release(); if (h) DestroyWindow(h);
  return p;
}
static volatile LONG installiert = 0;
static DWORD WINAPI einrichtThread(void*) {
  static const unsigned char pruefRichtung[] = {0x48, 0x63, 0x81, 0x68, 0x11, 0x00, 0x00, 0x4c, 0x8b, 0xc9, 0x83, 0xf8, 0x09};
  static const unsigned char pruefKopie[] = {0x48, 0x3b, 0xca, 0x74, 0x62, 0x8b, 0x02, 0x4c, 0x8d, 0x42, 0x08};
  static const unsigned char pruefZustand[] = {0x0f, 0xb6, 0x41, 0x28, 0x3c, 0x15, 0x75, 0x04, 0x84, 0xd2, 0x75, 0x15, 0x3a, 0xc2};
  if (!bytesPassen(base + 0x4f4ae0, pruefRichtung, sizeof pruefRichtung) || !bytesPassen(base + 0xa3bcf0, pruefKopie, sizeof pruefKopie)) { note("pruefbytes_passen_nicht_fl_version"); return 0; }
  if (MH_Initialize() != MH_OK && MH_Initialize() != MH_ERROR_ALREADY_INITIALIZED) { note("minhook_fehler"); return 0; }
  void* pr = presentAdresse(); if (!pr) { note("present_nicht_gefunden"); return 0; }
  if (MH_CreateHook((void*)(base + 0x4f4ae0), (void*)hookRichtung, (void**)&origRichtung) != MH_OK ||
      MH_CreateHook((void*)(base + 0xa3bcf0), (void*)hookKopie, (void**)&origKopie) != MH_OK ||
      MH_CreateHook(pr, (void*)hookPresent, (void**)&origPresent) != MH_OK) { note("haken_fehler"); return 0; }
  int ablauf = bytesPassen(base + 0x1fb4ad0, pruefZustand, sizeof pruefZustand) && MH_CreateHook((void*)(base + 0x1fb4ad0), (void*)hookZustand, (void**)&origZustand) == MH_OK;
  ablaufHaken = ablauf;
  int schilde = schildEinrichten();
  if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) { note("haken_fehler"); return 0; }
  { char z2[64]; snprintf(z2, sizeof z2, "\"ablauf\":%d,\"schild\":%d", ablauf, schilde); note("zusatzhaken", z2); }
  char z[200]; snprintf(z, sizeof z, "\"version\":\"%s\",\"an\":%d,\"auto\":%d,\"rom\":%d,\"verzoegerung_ms\":%d", einstVersion, einstAn, einstAuto, romEingerichtet(), einstVerzoegerung); note("bereit", z);
  if (einstAn && !alleEingerichtet() && !InterlockedExchange(&romSucheLaeuft, 1)) { HANDLE t = CreateThread(nullptr, 0, romSucheThread, nullptr, 0, nullptr); if (t) CloseHandle(t); else romSucheLaeuft = 0; }
  return 0;
}

extern "C" __declspec(dllexport) int mw_start(void) {
  if (InterlockedExchange(&installiert, 1)) return 2;
  HANDLE t = CreateThread(nullptr, 0, einrichtThread, nullptr, 0, nullptr); if (t) CloseHandle(t);
  return t ? 1 : 0;
}
extern "C" __declspec(dllexport) int mw_teams(unsigned heim, unsigned gast) {
  heimId = heim; gastId = gast; teamsBekannt = 1;
  if (!einstAn || !romEingerichtet()) { ereignisErledigt = 0; return 1; } // ohne ROM still
  char z[64]; snprintf(z, sizeof z, "\"heim\":%u,\"gast\":%u", heim, gast); note("teams", z);
  // Neues Spiel (auch das zweite in derselben FL-Sitzung): Zustand der letzten Partie verwerfen.
  // Vorher nur beim Periodenwechsel zurueck auf 0 -> nach Spielende ueber das Menue blieb "erledigt" stehen (Pad-Test 18.12. 13:36).
  if (zustand != Z_HALTEN && zustand != Z_LAEUFT) neuePartie(); // auch Z_WARTET: neue Partie verwirft die vorgemerkte Szene
  if (installiert && zustand != Z_HALTEN && zustand != Z_LAEUFT) helferStarten();
  return 1;
}

// Von Lua (Sider-Ereignis set_kits) einmal je Partie: Farben der gewaehlten Trikots. Wirkt beim naechsten Startzeichen.
extern "C" __declspec(dllexport) int mw_farben(int ht, int hh, int hs, int gt, int gh, int gs, int hk, int gk) {
  int f[6] = {ht, hh, hs, gt, gh, gs}; int ok = 1;
  for (int i = 0; i < 6; i++) { if (f[i] < 0 || f[i] > 0xFFFFFF) f[i] = -1; farben[i] = f[i]; }
  if (f[0] < 0 || f[3] < 0) ok = 0; // ohne Trikotfarbe beider Teams: Szene in Originalfarben
  farbenDa = ok;
  char z[200]; snprintf(z, sizeof z, "\"heim_kit\":%d,\"gast_kit\":%d,\"heim\":\"%06X/%06X/%06X\",\"gast\":\"%06X/%06X/%06X\",\"gueltig\":%d",
    hk, gk, f[0] & 0xFFFFFF, f[1] & 0xFFFFFF, f[2] & 0xFFFFFF, f[3] & 0xFFFFFF, f[4] & 0xFFFFFF, f[5] & 0xFFFFFF, ok);
  note("trikotfarben", z);
  return ok;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD grund, LPVOID) {
  if (grund == DLL_PROCESS_ATTACH) {
    selbst = h; DisableThreadLibraryCalls(h); InitializeCriticalSection(&logSperre);
    base = (uintptr_t)GetModuleHandleW(nullptr);
    GetModuleFileNameW(h, dllOrdner, MAX_PATH); wchar_t* s = wcsrchr(dllOrdner, L'\\'); if (s) *s = 0;
    einstellungen();
    CreateDirectoryW(datenOrdner, nullptr);
    swprintf(logPfad, MAX_PATH, L"%s\\fl27-dll.jsonl", datenOrdner);
    note("geladen");
  }
  return TRUE;
}
