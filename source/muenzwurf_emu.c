// muenzwurf-emu.exe - Hilfsprogramm der FL27-Muenzwurf-Mod.
// Spielt die Muenzwurf-Szene aus der ROM des Nutzers (ISS 1994, Europa) mit LakeSnes (MIT) ab.
// Die Mod enthaelt keine ROM-Daten: nur eine Tastenfolge (eigene Eingaben) und RAM-Adressen.
// Zwischenspeicher (Emulator-Spielstand) entsteht nur lokal unter <FL-Ordner>\FL27-Muenzwurf-Daten (nie im Mod-Ordner).
//
// Aufrufe:
//   muenzwurf-emu.exe einrichten "PFAD\ZUR\ROM.sfc"   ROM pruefen (SHA-1), Szenen-Spielstand lokal anlegen
//   muenzwurf-emu.exe szene [--fenster] [--auto] [--rom iss]  Szene abspielen (geteilter Speicher fuer die DLL)
//   muenzwurf-emu.exe selbsttest [iss]            kopfloser Ablauftest ohne Fenster
//   muenzwurf-emu.exe waehlen iss                 aktive Version festlegen (beide koennen eingerichtet sein)
//   muenzwurf-emu.exe pruefen                          nur Status: ROM-Pfad, Pruefsumme, Spielstand vorhanden
// Umgebungsvariable FL27_MUENZWURF_DATEN ersetzt das Datenverzeichnis (nur fuer Tests).
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "snes.h"
#include "muenzwurf_protokoll.h"

// ---------------------------------------------------------------- Konstanten (keine ROM-Daten)
// Je unterstuetzter ROM ein Profil: Pruefsumme, eigene Tastenfolge, RAM-Adressen der Szene, Selbsttest-Wege.
typedef struct { const char* was; int tasten; int bilder; } Schritt;
// Teamwahl-Marker in der Folge: "t1" = Teamauswahl Spieler 1 steht, "t2" = Teamauswahl Gegner steht.
enum { T_B = 1 << 0, T_Y = 1 << 1, T_SEL = 1 << 2, T_START = 1 << 3, T_U = 1 << 4, T_D = 1 << 5, T_L = 1 << 6, T_R = 1 << 7, T_A = 1 << 8, T_X = 1 << 9, T_TL = 1 << 10, T_TR = 1 << 11 };
typedef struct { const char* name; int vorlauf; int zeilenRunter; int gewinner, anstoss, links; int zweitesA; } Weg;
typedef struct {
  const char* kurz; const char* sha1; const char* name;
  const Schritt* folge; int folgeN;
  int pruefVorlauf;                 // Bilder nach dem Einricht-Stand, bis A den Wurf startet
  uint32_t cursor, phase, wurf, gewinner, seitenwahl, zeile, anstossRoh;
  int gewinnerAusSeitenwahl;        // 1: Gewinner = Seitenwahl-Wert beim Eintritt in Phase 2 (ISS)
  int endeAdr, endeWert;            // -1: Szene endet, wenn Phase auf 0 faellt; sonst: wenn RAM16(endeAdr) != endeWert
  int testVorA, testNachA;          // Selbsttest: Bilder vor dem ersten A (plus Weg-Vorlauf) und danach
  const Weg* wege; int wegeN;
} Profil;

// Seit 19.12. nur noch ISS (Europa, 1994): Entscheidung Nutzertest 19.12., ISS Deluxe gestrichen.
// ISS (Europa, 1994), bestimmt am 18.12.2026 im Emulator, 4 Wege mit Bildbeleg (Anzeige oben: linkes Team zuerst).
// Der Einricht-Stand liegt hier direkt auf der bereiten Kopf/Zahl-Wahl.
static const Schritt FOLGE_ISS[] = {
  {"lauf", 0, 1000},
  {"tipp", T_START, 0}, {"lauf", 0, 600},
  {"tipp", T_A, 0}, {"lauf", 0, 120}, {"tipp", T_A, 0}, {"lauf", 0, 120}, {"t1", 0, 0}, {"tipp", T_A, 0}, {"lauf", 0, 120},
  {"t2", 0, 0}, {"tipp", T_A, 0}, {"lauf", 0, 120}, {"tipp", T_A, 0}, {"lauf", 0, 120}, {"tipp", T_A, 0}, {"lauf", 0, 120},
  {"lauf", 0, 200},
};
static const Weg WEGE_ISS[] = {
  {"gewonnen_ball", 7, 0, 1, 1, 1, 1}, // CPU waehlt hier Zeile 2 (Bildbeleg 18.12.: Italien/1P links)
  {"gewonnen_seite1", 7, 1, 1, 2, 1, 1}, {"gewonnen_seite2", 7, 2, 1, 2, 2, 1},
  {"cpu_waehlt_seite", 0, 0, 2, 1, 2, 0},
};
static const Profil PROFILE[] = {
  {"iss", "688fd46ee8fb2fcf0549031265a8998cd640e7b5", "International Superstar Soccer (Europe)",
   FOLGE_ISS, sizeof FOLGE_ISS / sizeof FOLGE_ISS[0], 0,
   0x1942, 0x1964, 0x1968, 0, 0x195A, 0x194E, 0x1940, 1, 0x00B8, 3, 0, 540, WEGE_ISS, sizeof WEGE_ISS / sizeof WEGE_ISS[0]},
};
#define PROFILE_N (int)(sizeof PROFILE / sizeof PROFILE[0])
// Bedeutung der Adressen (beide Versionen gleich aufgebaut):
//   cursor: 0 = obere Muenze (Kopf), 1 = untere (Zahl); phase: 0 Wahl offen, 1 Wurf, 2 Gewinnerwahl, 3 Abschluss (CPU waehlt Seite)
//   wurf: 2 Flug, 3 Landung, 4 Ergebnis; gewinner (nur ISSD): 0 = 1P, 1 = CPU
//   seitenwahl: 1 = 1P waehlt die Seite, ffff = CPU; zeile: 1 = Waehlender links, 2 = rechts
static const Profil* P; // aktives Profil

// ---------------------------------------------------------------- Hilfen
static wchar_t datenDir[MAX_PATH];
static FILE* protokoll;

static void logEreignis(const char* ereignis, const char* zusatz) {
  if (!protokoll) return;
  SYSTEMTIME t; GetLocalTime(&t);
  fprintf(protokoll, "{\"zeit\":\"%04d-%02d-%02dT%02d:%02d:%02d\",\"tick\":%lu,\"ereignis\":\"%s\"%s%s}\n",
          t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetTickCount(), ereignis, zusatz ? "," : "", zusatz ? zusatz : "");
  fflush(protokoll);
}

static int datenVerzeichnis(void) {
  DWORD n = GetEnvironmentVariableW(L"FL27_MUENZWURF_DATEN", datenDir, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) {
    // Standard: <FL-Ordner>\FL27-Muenzwurf-Daten (Programm liegt in <FL>\SiderAddons\content\muenzwurf).
    // Nicht unter AppData: dort sehen verschiedene Umgebungen (App-Container) verschiedene Ordner (Pad-Test 18.12.).
    GetModuleFileNameW(NULL, datenDir, MAX_PATH);
    for (int i = 0; i < 4; i++) { wchar_t* s = wcsrchr(datenDir, L'\\'); if (!s) return 0; *s = 0; }
    if (wcslen(datenDir) >= MAX_PATH - 32) return 0;
    wcscat(datenDir, L"\\FL27-Muenzwurf-Daten");
  }
  CreateDirectoryW(datenDir, NULL);
  wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s\\protokoll.jsonl", datenDir);
  protokoll = _wfopen(p, L"a");
  return 1;
}
static void datei(wchar_t* out, const wchar_t* name) { swprintf(out, MAX_PATH, L"%s\\%s", datenDir, name); }

static uint8_t* ladeDatei(const wchar_t* pfad, long* groesse) {
  FILE* f = _wfopen(pfad, L"rb"); if (!f) return NULL;
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  if (n <= 0 || n > 16 * 1024 * 1024) { fclose(f); return NULL; }
  uint8_t* d = (uint8_t*)malloc(n); if (!d) { fclose(f); return NULL; }
  if (fread(d, 1, n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
  fclose(f); *groesse = n; return d;
}
// ---------------------------------------------------------------- ZIP lesen (nur im Speicher, nichts wird entpackt abgelegt)
// Eigene kurze Inflate-Umsetzung nach RFC 1951 (Methode 0 = gespeichert, 8 = Deflate).
typedef struct { const uint8_t* q; size_t qn, qp; uint32_t bits; int nb; uint8_t* z; size_t zn, zp; int fehler; } Inf;
static int infBit(Inf* s, int n) {
  while (s->nb < n) { if (s->qp >= s->qn) { s->fehler = 1; return 0; } s->bits |= (uint32_t)s->q[s->qp++] << s->nb; s->nb += 8; }
  int v = (int)(s->bits & ((1u << n) - 1)); s->bits >>= n; s->nb -= n; return v;
}
typedef struct { short anz[16], sym[320]; } Huff;
static void huffBau(Huff* h, const uint8_t* len, int n) {
  short off[16]; memset(h->anz, 0, sizeof h->anz);
  for (int i = 0; i < n; i++) h->anz[len[i]]++;
  h->anz[0] = 0; off[1] = 0; for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h->anz[i];
  for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (short)i;
}
static int huffLies(Inf* s, const Huff* h) {
  int code = 0, first = 0, index = 0;
  for (int l = 1; l < 16; l++) { code |= infBit(s, 1); int c = h->anz[l]; if (code - c < first) return h->sym[index + (code - first)];
    index += c; first += c; first <<= 1; code <<= 1; if (s->fehler) return -1; }
  s->fehler = 1; return -1;
}
static void infAus(Inf* s, uint8_t b) { if (s->zp < s->zn) s->z[s->zp++] = b; else s->fehler = 1; }
static int infBlock(Inf* s, const Huff* lh, const Huff* dh) {
  static const short LB[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
  static const short LE[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
  static const short DB[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
  static const short DE[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
  for (;;) {
    int sym = huffLies(s, lh); if (s->fehler || sym < 0) return 0;
    if (sym < 256) { infAus(s, (uint8_t)sym); continue; }
    if (sym == 256) return 1;
    sym -= 257; if (sym >= 29) return 0;
    int len = LB[sym] + infBit(s, LE[sym]);
    int ds = huffLies(s, dh); if (ds < 0 || ds >= 30) return 0;
    size_t dist = (size_t)(DB[ds] + infBit(s, DE[ds])); if (dist > s->zp) return 0;
    while (len--) { infAus(s, s->z[s->zp - dist]); if (s->fehler) return 0; }
  }
}
static int inflateRoh(const uint8_t* q, size_t qn, uint8_t* z, size_t zn) {
  Inf s; memset(&s, 0, sizeof s); s.q = q; s.qn = qn; s.z = z; s.zn = zn;
  int letzter;
  do {
    letzter = infBit(&s, 1); int typ = infBit(&s, 2);
    if (typ == 0) { s.bits = 0; s.nb = 0; if (s.qp + 4 > s.qn) return 0; unsigned n = s.q[s.qp] | s.q[s.qp + 1] << 8; s.qp += 4;
      if (s.qp + n > s.qn || s.zp + n > s.zn) return 0; memcpy(s.z + s.zp, s.q + s.qp, n); s.qp += n; s.zp += n; }
    else if (typ == 1) { static Huff lh, dh; static int fertig; if (!fertig) { uint8_t l[288]; int i = 0;
        for (; i < 144; i++) l[i] = 8; for (; i < 256; i++) l[i] = 9; for (; i < 280; i++) l[i] = 7; for (; i < 288; i++) l[i] = 8; huffBau(&lh, l, 288);
        for (i = 0; i < 30; i++) l[i] = 5; huffBau(&dh, l, 30); fertig = 1; }
      if (!infBlock(&s, &lh, &dh)) return 0; }
    else if (typ == 2) {
      static const uint8_t ORD[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
      int nl = infBit(&s, 5) + 257, nd = infBit(&s, 5) + 1, nc = infBit(&s, 4) + 4; uint8_t l[320]; memset(l, 0, sizeof l);
      for (int i = 0; i < nc; i++) l[ORD[i]] = (uint8_t)infBit(&s, 3);
      Huff ch; huffBau(&ch, l, 19); int i = 0; memset(l, 0, sizeof l);
      while (i < nl + nd) { int sym = huffLies(&s, &ch); if (sym < 0) return 0;
        if (sym < 16) l[i++] = (uint8_t)sym;
        else { int rep, wert = 0; if (sym == 16) { if (!i) return 0; wert = l[i - 1]; rep = 3 + infBit(&s, 2); } else if (sym == 17) rep = 3 + infBit(&s, 3); else rep = 11 + infBit(&s, 7);
          if (i + rep > nl + nd) return 0; while (rep--) l[i++] = (uint8_t)wert; } }
      Huff lh, dh; huffBau(&lh, l, nl); huffBau(&dh, l + nl, nd);
      if (!infBlock(&s, &lh, &dh)) return 0; }
    else return 0;
    if (s.fehler) return 0;
  } while (!letzter);
  return s.zp == zn;
}
static uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
// Ruft fuer jeden Eintrag eines ZIP (Zentralverzeichnis) die Funktion auf; Name als UTF-8.
typedef int (*ZipEintragFn)(const char* name, const uint8_t* zip, long zn, uint32_t lokal, uint32_t gepackt, uint32_t groesse, int methode, void* ctx);
static int zipDurchgehen(const uint8_t* d, long n, ZipEintragFn fn, void* ctx) {
  long e = n - 22; while (e >= 0 && le32(d + e) != 0x06054b50) e--;
  if (e < 0) return 0;
  uint32_t anz = le16(d + e + 10), cd = le32(d + e + 16);
  for (uint32_t i = 0; i < anz && cd + 46 <= (uint32_t)n && le32(d + cd) == 0x02014b50; i++) {
    int methode = le16(d + cd + 10); uint32_t gepackt = le32(d + cd + 20), groesse = le32(d + cd + 24);
    int nl = le16(d + cd + 28), xl = le16(d + cd + 30), kl = le16(d + cd + 32); uint32_t lokal = le32(d + cd + 42);
    char name[260]; int m = nl < 259 ? nl : 259; memcpy(name, d + cd + 46, m); name[m] = 0;
    if (fn(name, d, n, lokal, gepackt, groesse, methode, ctx)) return 1;
    cd += 46 + nl + xl + kl;
  }
  return 0;
}
static uint8_t* zipEintragLesen(const uint8_t* d, long n, uint32_t lokal, uint32_t gepackt, uint32_t groesse, int methode, long* aus) {
  if (lokal + 30 > (uint32_t)n || le32(d + lokal) != 0x04034b50 || groesse == 0 || groesse > 16u * 1024 * 1024) return NULL;
  uint32_t start = lokal + 30 + le16(d + lokal + 26) + le16(d + lokal + 28);
  if (start + gepackt > (uint32_t)n) return NULL;
  uint8_t* z = (uint8_t*)malloc(groesse); if (!z) return NULL;
  int ok = methode == 0 ? (gepackt == groesse && (memcpy(z, d + start, groesse), 1)) : methode == 8 ? inflateRoh(d + start, gepackt, z, groesse) : 0;
  if (!ok) { free(z); return NULL; }
  *aus = (long)groesse; return z;
}
static int endetAuf(const char* s, const char* e) { size_t a = strlen(s), b = strlen(e); return a >= b && !_stricmp(s + a - b, e); }
typedef struct { const char* gesucht; uint8_t* daten; long n; } ZipSuche;
static int zipSucheFn(const char* name, const uint8_t* zip, long zn, uint32_t lokal, uint32_t gepackt, uint32_t groesse, int methode, void* ctx) {
  ZipSuche* s = (ZipSuche*)ctx; if (strcmp(name, s->gesucht)) return 0;
  s->daten = zipEintragLesen(zip, zn, lokal, gepackt, groesse, methode, &s->n); return 1;
}
// ROM-Daten lesen: normale Datei oder "ARCHIV.zip|EINTRAG" (nur lesen, im Speicher entpacken).
// .smc mit 512-Byte-Kopiererkopf: Kopf weglassen (Pruefsumme und Emulator brauchen die reine ROM).
static uint8_t* ladeRomDaten(const wchar_t* pfad, long* groesse) {
  const wchar_t* trenn = wcschr(pfad, L'|'); uint8_t* d = NULL; long n = 0;
  if (!trenn) d = ladeDatei(pfad, &n);
  else {
    wchar_t zp[MAX_PATH]; size_t l = (size_t)(trenn - pfad); if (l >= MAX_PATH) return NULL; wcsncpy(zp, pfad, l); zp[l] = 0;
    long zn = 0; uint8_t* zip = ladeDatei(zp, &zn); if (!zip) return NULL;
    char gesucht[260]; WideCharToMultiByte(CP_UTF8, 0, trenn + 1, -1, gesucht, sizeof gesucht, NULL, NULL);
    ZipSuche s = {gesucht, NULL, 0}; zipDurchgehen(zip, zn, zipSucheFn, &s); free(zip); d = s.daten; n = s.n;
  }
  if (!d) return NULL;
  if (n % 1024 == 512 && n > 512) { memmove(d, d + 512, n - 512); n -= 512; }
  *groesse = n; return d;
}

static int schreibeDateiAtomar(const wchar_t* pfad, const void* d, size_t n) {
  wchar_t tmp[MAX_PATH]; swprintf(tmp, MAX_PATH, L"%s.tmp", pfad);
  FILE* f = _wfopen(tmp, L"wb"); if (!f) return 0;
  int ok = fwrite(d, 1, n, f) == n; ok = (fclose(f) == 0) && ok;
  if (!ok) { DeleteFileW(tmp); return 0; }
  return MoveFileExW(tmp, pfad, MOVEFILE_REPLACE_EXISTING) != 0;
}

// ---------------------------------------------------------------- SHA-1 (eigene kurze Umsetzung)
typedef struct { uint32_t h[5]; uint64_t n; uint8_t b[64]; int k; } Sha1;
static uint32_t rol(uint32_t x, int s) { return (x << s) | (x >> (32 - s)); }
static void sha1Block(Sha1* c, const uint8_t* p) {
  uint32_t w[80];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  uint32_t a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3], e = c->h[4];
  for (int i = 0; i < 80; i++) {
    uint32_t f, k;
    if (i < 20) { f = (b & cc) | (~b & d); k = 0x5A827999; } else if (i < 40) { f = b ^ cc ^ d; k = 0x6ED9EBA1; }
    else if (i < 60) { f = (b & cc) | (b & d) | (cc & d); k = 0x8F1BBCDC; } else { f = b ^ cc ^ d; k = 0xCA62C1D6; }
    uint32_t t = rol(a, 5) + f + e + k + w[i]; e = d; d = cc; cc = rol(b, 30); b = a; a = t;
  }
  c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e;
}
static void sha1Hex(const uint8_t* d, size_t n, char out[41]) {
  Sha1 c = {{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, 0, {0}, 0};
  size_t i = 0; for (; i + 64 <= n; i += 64) sha1Block(&c, d + i);
  uint8_t last[128] = {0}; size_t r = n - i; memcpy(last, d + i, r); last[r] = 0x80;
  size_t total = (r + 9 <= 64) ? 64 : 128; uint64_t bits = (uint64_t)n * 8;
  for (int k = 0; k < 8; k++) last[total - 1 - k] = (uint8_t)(bits >> (8 * k));
  sha1Block(&c, last); if (total == 128) sha1Block(&c, last + 64);
  for (int k = 0; k < 5; k++) sprintf(out + k * 8, "%08x", c.h[k]);
}
static const Profil* profilZuSha(const char* sha) { for (int i = 0; i < PROFILE_N; i++) if (!strcmp(sha, PROFILE[i].sha1)) return &PROFILE[i]; return NULL; }
static const Profil* profilZuKurz(const wchar_t* k) {
  for (int i = 0; i < PROFILE_N; i++) { wchar_t w[16]; swprintf(w, 16, L"%hs", PROFILE[i].kurz); if (!_wcsicmp(k, w)) return &PROFILE[i]; }
  return NULL;
}
static const char* romErlaubt(const char* sha) { const Profil* p = profilZuSha(sha); return p ? p->name : NULL; }
// Dateinamen je Version: szene-iss.state, rom-pfad-iss.txt
static void profilDatei(wchar_t* out, const Profil* p, const wchar_t* stamm, const wchar_t* endung) {
  wchar_t n[64]; swprintf(n, 64, L"%s-%hs.%s", stamm, p->kurz, endung); datei(out, n);
}

// ---------------------------------------------------------------- Emulator
static Snes* snes;
static uint8_t pixel[512 * 480 * 4];
static int tastenJetzt;
static void setzeTasten(int m) { tastenJetzt = m; for (int i = 0; i < 12; i++) snes_setButtonState(snes, 1, i, (m >> i) & 1); }
static uint16_t ram16(uint32_t a) { return (uint16_t)(snes->ram[a] | snes->ram[a + 1] << 8); }

// ROM laden: liest die Nutzer-ROM nur, prueft die Pruefsumme. 1 = ok.
static int ladeRom(const wchar_t* pfad, char sha[41]) {
  long n = 0; uint8_t* rom = ladeRomDaten(pfad, &n);
  if (!rom) { logEreignis("rom_nicht_lesbar", NULL); return 0; }
  sha1Hex(rom, (size_t)n, sha);
  if (!romErlaubt(sha)) { char z[96]; snprintf(z, sizeof z, "\"sha1\":\"%s\"", sha); logEreignis("rom_unbekannt", z); free(rom); return 0; }
  if (P && P != profilZuSha(sha)) { logEreignis("rom_passt_nicht_zur_version", NULL); free(rom); return 0; }
  P = profilZuSha(sha);
  snes = snes_init(); snes_setPixelFormat(snes, pixelFormatXRGB);
  int ok = snes_loadRom(snes, rom, (int)n);
  free(rom); // Kopie liegt nur im Arbeitsspeicher des Emulators
  if (!ok) { logEreignis("rom_nicht_ladbar", NULL); return 0; }
  return 1;
}
static int romPfadLesen(wchar_t* pfad) {
  wchar_t p[MAX_PATH]; profilDatei(p, P, L"rom-pfad", L"txt");
  FILE* f = _wfopen(p, L"r, ccs=UTF-8"); if (!f) return 0;
  int ok = fgetws(pfad, MAX_PATH, f) != NULL; fclose(f);
  if (!ok) return 0;
  size_t n = wcslen(pfad); while (n && (pfad[n - 1] == L'\n' || pfad[n - 1] == L'\r')) pfad[--n] = 0;
  return n > 0;
}
static int ladeSpielstand(void) {
  wchar_t p[MAX_PATH]; profilDatei(p, P, L"szene", L"state"); long n = 0; uint8_t* d = ladeDatei(p, &n);
  if (!d) return 0; int ok = snes_loadState(snes, d, (int)n); free(d); return ok;
}
// aktive Version: Datei aktiv.txt (Kurzname); ohne Datei die erste eingerichtete Version
static const Profil* aktivesProfil(void) {
  wchar_t p[MAX_PATH]; datei(p, L"aktiv.txt"); FILE* f = _wfopen(p, L"r");
  if (f) { wchar_t k[16] = {0}; if (fgetws(k, 16, f)) { size_t n = wcslen(k); while (n && (k[n-1] == L'\n' || k[n-1] == L'\r')) k[--n] = 0; } fclose(f); const Profil* q = profilZuKurz(k); if (q) return q; }
  for (int i = 0; i < PROFILE_N; i++) { profilDatei(p, &PROFILE[i], L"szene", L"state"); if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) return &PROFILE[i]; }
  return NULL;
}
static int aktivSetzen(const Profil* q) { wchar_t p[MAX_PATH]; datei(p, L"aktiv.txt"); return schreibeDateiAtomar(p, q->kurz, strlen(q->kurz)); }
// Lebenszeichen fuer die DLL auch waehrend der Vorbereitung (Teamwahl kann ~30 s dauern, z. B. gleiches Team auf beiden Seiten;
// ohne Herzschlag hielt die DLL den Helfer nach 15 s fuer haengend - Nutzertest 18.12. 21:08).
static volatile uint32_t* herzschlagZeiger;
// Trikotfarben: feste Farbeintraege (CGRAM-Index -> BGR555), vor jedem Bild gesetzt. Die ROM bleibt unveraendert.
static int farbeN; static uint8_t farbeIdx[64]; static uint16_t farbeWert[64]; static int farbenAb; // farbenAb: erst ab Szenenstart setzen
// ISS schreibt im Auswahlmenue nach dem Wurf jedes zweite Bild die eigenen Teamfarben in die Kapitaens-Paletten 8/9.
// Nur vor jedem Bild setzen reichte nicht (Trikots flackerten, Nutzertest 19.12.): bei ISS haelt der PPU die Trikotfarben
// zusaetzlich bei jedem Schreibzugriff fest (ppuHalte, kleiner Zusatz in LakeSnes ppu.c, siehe lakesnes-cgram-halten.patch).
static void farbenSetzen(void) {
  if (!farbenAb) return; int halten = P && !strcmp(P->kurz, "iss");
  for (int i = 0; i < farbeN; i++) { snes->ppu->cgram[farbeIdx[i]] = farbeWert[i]; if (halten) { ppuHalteWert[farbeIdx[i]] = farbeWert[i]; ppuHalte[farbeIdx[i]] = 1; } }
}
static void bildLauf(void) { farbenSetzen(); snes_runFrame(snes); }
static void bilder(int n) { for (int i = 0; i < n; i++) { bildLauf(); if (herzschlagZeiger && (i & 15) == 0) *herzschlagZeiger = GetTickCount(); } }
static void tipp(int m) { setzeTasten(m); bilder(2); setzeTasten(0); bilder(10); }

// ---------------------------------------------------------------- Szenen-Auswertung
typedef struct { int phaseAlt, wahl, gewinner, anstoss, zeile, seiteVon1P, fertig, gesehenPhase1, gesehenPhase3, ergebnisSichtbar; } Verlauf;
static void verfolge(Verlauf* v) {
  int ph = ram16(P->phase);
  if (ph == 1) {
    v->gesehenPhase1 = 1; v->wahl = ram16(P->cursor) ? 1 : 0;
    if (!P->gewinnerAusSeitenwahl && ram16(P->wurf) >= 3) v->gewinner = ram16(P->gewinner) == 0 ? 1 : 2;
    // ISS: Ergebnis sichtbar (Wurf 4) -> Seitenwahl-Feld zeigt, wer am Zug ist (1 = 1P hat gewonnen).
    // Gewinnt 1P, bleibt die Phase bis zu seiner Wahl auf 1 (Bildbeleg 18.12.).
    if (P->gewinnerAusSeitenwahl && ram16(P->wurf) == 4) { v->gewinner = ram16(P->seitenwahl) == 1 ? 1 : 2; v->ergebnisSichtbar = 1; }
  }
  if (ph == 2 || ph == 3) {
    // ISS: Wer beim Eintritt in die Gewinnerwahl am Zug ist (Seitenwahl-Feld 1 = 1P), hat den Wurf gewonnen.
    if (P->gewinnerAusSeitenwahl && !v->gesehenPhase3 && !v->gewinner) v->gewinner = ram16(P->seitenwahl) == 1 ? 1 : 2;
    // Nur der letzte Wert vor dem Schliessen zaehlt (in Phase 1 stehen dort Zwischenwerte).
    v->anstoss = ram16(P->anstossRoh);
    int z = ram16(P->zeile); if (z == 1 || z == 2) v->zeile = z;
    int s = ram16(P->seitenwahl); v->seiteVon1P = (s == 1) ? 1 : 2;
    v->gesehenPhase3 = 1; // Wahl-Phase erreicht (2 oder 3)
  }
  if (v->gesehenPhase3) {
    if (P->endeAdr < 0) { if (ph == 0) v->fertig = 1; }                      // ISSD: Phase faellt auf 0
    else if (ram16((uint32_t)P->endeAdr) != (uint16_t)P->endeWert && v->zeile) v->fertig = 1; // ISS: Spielbild beginnt
  }
  v->phaseAlt = ph;
}
// Ergebnis aus Sicht 1P. Regel aus 7 Messwegen mit Bildbeleg (BERICHT, Teil B):
// Wer die Seite waehlt (A_SEITENWAHL zuletzt 1 = 1P, sonst 2P), stoesst NICHT an.
// Zeile 1 = der Seitenwaehlende beginnt links, Zeile 2 = rechts. A_ANSTOSS wird nur protokolliert (nicht eindeutig).
static int auswerten(const Verlauf* v, MwErgebnis* e) {
  if (!v->fertig || (v->gewinner != 1 && v->gewinner != 2) || (v->zeile != 1 && v->zeile != 2) || (v->seiteVon1P != 1 && v->seiteVon1P != 2)) return 0;
  int waehler = v->seiteVon1P;
  e->wahl = v->wahl; e->gewinner = v->gewinner; e->anstoss = 3 - waehler;
  e->links = (v->zeile == 1) ? waehler : 3 - waehler; e->quelle = 1;
  return 1;
}
static void ergebnisSpeichern(const MwErgebnis* e) {
  int mz = e->wahl < 0 || e->wahl > 1 ? -1 : (e->gewinner == 1 ? e->wahl : 1 - e->wahl); // tatsaechliche Muenzseite
  char j[256]; int n = snprintf(j, sizeof j, "{\"muenze\":\"%s\",\"wahl\":\"%s\",\"gewinner\":%d,\"anstoss\":%d,\"links\":%d,\"quelle\":%d,\"tick\":%lu}\n",
    mz == 0 ? "kopf" : mz == 1 ? "zahl" : "?", e->wahl == 0 ? "kopf" : e->wahl == 1 ? "zahl" : "keine", e->gewinner, e->anstoss, e->links, e->quelle, GetTickCount());
  wchar_t p[MAX_PATH]; datei(p, L"letztes-ergebnis.json"); schreibeDateiAtomar(p, j, (size_t)n);
  j[n - 1] = 0; char z[300]; snprintf(z, sizeof z, "\"ergebnis\":%s", j); logEreignis("ergebnis", z);
}

// ---------------------------------------------------------------- einrichten
static int einrichten(const wchar_t* romPfad) {
  char sha[41] = {0};
  if (!ladeRom(romPfad, sha)) { fprintf(stderr, "ROM nicht erlaubt oder nicht lesbar.\n"); return 10; }
  for (int i = 0; i < P->folgeN; i++) {
    const Schritt* s = &P->folge[i];
    if (s->was[0] == 'l') bilder(s->bilder);
    // "t1"/"t2": frueher Teamwahl-Stand; seit dem festen Teampaar ohne Bedeutung
    else if (s->was[0] == 't' && s->was[1] != 'i') {}
    else tipp(s->tasten);
  }
  int sz = snes_saveState(snes, NULL); uint8_t* st = (uint8_t*)malloc(sz); snes_saveState(snes, st);
  // Pruefen: nach pruefVorlauf Bildern steht die Kopf/Zahl-Wahl; ein Druck auf A muss den Wurf starten (Phase 1).
  bilder(P->pruefVorlauf); setzeTasten(T_A); bilder(2); setzeTasten(0);
  int gefunden = 0; for (int i = 0; i < 100 && !gefunden; i++) { bilder(1); if (ram16(P->phase) == 1) gefunden = P->pruefVorlauf + i + 1; }
  if (!gefunden) { logEreignis("einrichten_szene_nicht_gefunden", NULL); free(st); fprintf(stderr, "Szene nicht gefunden.\n"); return 11; }
  wchar_t p[MAX_PATH]; profilDatei(p, P, L"szene", L"state");
  if (!schreibeDateiAtomar(p, st, (size_t)sz)) { free(st); return 12; }
  free(st);
  profilDatei(p, P, L"rom-pfad", L"txt"); FILE* f = _wfopen(p, L"w, ccs=UTF-8"); if (f) { fputws(romPfad, f); fclose(f); }
  aktivSetzen(P);
  char z[200]; snprintf(z, sizeof z, "\"version\":\"%s\",\"sha1\":\"%s\",\"bilder_bis_wurf\":%d,\"stand_bytes\":%d", P->kurz, sha, gefunden, sz);
  logEreignis("eingerichtet", z); printf("eingerichtet: %s, Wurf startet nach %d Bildern\n", romErlaubt(sha), gefunden);
  return 0;
}

static int vorbereiten(void) {
  wchar_t rom[MAX_PATH]; char sha[41];
  if (!P) P = aktivesProfil();
  if (!P) { logEreignis("keine_version_eingerichtet", NULL); return 20; }
  if (!romPfadLesen(rom)) { logEreignis("keine_rom_gewaehlt", NULL); return 20; }
  if (!ladeRom(rom, sha)) return 21;
  if (!ladeSpielstand()) { logEreignis("spielstand_fehlt_oder_passt_nicht", NULL); return 22; }
  return 0;
}

// ---------------------------------------------------------------- Trikotfarben (seit 18.12. spaet statt Laender-Tabelle)
// Festes Teampaar aus dem Szenen-Stand der ROM. Die Kapitaene der Wurf-Szene sind Sprites; ISS und ISS Deluxe gleich aufgebaut
// (offline im Emulator bestimmt, Markierfarben mit Bildbeleg): Palette 8 = linker Kapitaen = Spieler 1 (1P), Palette 9 = rechter.
// Je Palette: Eintrag 7..9 Trikot (dunkel, mittel, hell), 10..12 Hose, 13..14 Stutzen (dunkel, hell).
static uint16_t bgr555(int rgb, int prozent) {
  int r = ((rgb >> 16) & 255) * prozent / 100, g = ((rgb >> 8) & 255) * prozent / 100, b = (rgb & 255) * prozent / 100;
  if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
  return (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}
static void teilSetzen(int palette, int erster, int anzahl, int rgb) {
  // hellster Ton = FL-Farbe; dunklere Stufen fuer die Schattierung des Sprites
  static const int STUFE3[3] = {55, 78, 100}, STUFE2[2] = {62, 100};
  if (rgb < 0) return;
  for (int i = 0; i < anzahl && farbeN < 64; i++) { farbeIdx[farbeN] = (uint8_t)(palette * 16 + erster + i); farbeWert[farbeN++] = bgr555(rgb, anzahl == 3 ? STUFE3[i] : STUFE2[i]); }
}
static int farbAbstand(int a, int b) { int dr = ((a >> 16) & 255) - ((b >> 16) & 255), dg = ((a >> 8) & 255) - ((b >> 8) & 255), db = (a & 255) - (b & 255);
  return (2 * dr * dr + 4 * dg * dg + 3 * db * db) / 9; } // grob nach Helligkeitsempfinden gewichtet
static int helligkeit(int c) { return (((c >> 16) & 255) * 30 + ((c >> 8) & 255) * 59 + (c & 255) * 11) / 100; }
#define FARBE_ZU_AEHNLICH 2500 // etwa 50 Stufen Abstand
// Ausweichregel, wenn die Trikots beider Teams zu aehnlich sind: das zweite Team (rechts) nimmt seine Hosenfarbe als Trikot,
// wenn die sich abhebt; sonst eine helle oder dunkle Variante (weiss gegen dunkles Trikot, fast schwarz gegen helles).
static void trikotsSetzen(const int links[3], const int rechts[3]) {
  farbeN = 0; int r[3] = {rechts[0], rechts[1], rechts[2]}; const char* regel = "keine";
  if (links[0] >= 0 && r[0] >= 0 && farbAbstand(links[0], r[0]) < FARBE_ZU_AEHNLICH) {
    if (r[1] >= 0 && farbAbstand(links[0], r[1]) >= FARBE_ZU_AEHNLICH) { int h = r[0]; r[0] = r[1]; r[1] = h; regel = "hose_als_trikot"; }
    else { r[0] = helligkeit(links[0]) < 128 ? 0xF0F0F0 : 0x202020; regel = helligkeit(links[0]) < 128 ? "hell" : "dunkel"; }
  }
  teilSetzen(8, 7, 3, links[0]); teilSetzen(8, 10, 3, links[1]); teilSetzen(8, 13, 2, links[2]);
  teilSetzen(9, 7, 3, r[0]); teilSetzen(9, 10, 3, r[1]); teilSetzen(9, 13, 2, r[2]);
  char z[160]; snprintf(z, sizeof z, "\"links\":\"%06X/%06X/%06X\",\"rechts\":\"%06X/%06X/%06X\",\"ausweich\":\"%s\"",
    links[0] & 0xFFFFFF, links[1] & 0xFFFFFF, links[2] & 0xFFFFFF, r[0] & 0xFFFFFF, r[1] & 0xFFFFFF, r[2] & 0xFFFFFF, regel);
  logEreignis("trikotfarben", z);
}
// ---------------------------------------------------------------- Ton (nur zur Laufzeit, waveOut 48 kHz Stereo)
#define TON_RATE 48000
#define TON_PRO_BILD (TON_RATE / 50)
#define TON_PUFFER 8
static HWAVEOUT tonGeraet; static WAVEHDR tonKopf[TON_PUFFER]; static int16_t tonDaten[TON_PUFFER][TON_PRO_BILD * 2]; static int tonNaechster, tonVerworfen;
static void tonStart(void) {
  WAVEFORMATEX wf; memset(&wf, 0, sizeof wf); wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = TON_RATE; wf.wBitsPerSample = 16;
  wf.nBlockAlign = 4; wf.nAvgBytesPerSec = TON_RATE * 4;
  if (waveOutOpen(&tonGeraet, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { tonGeraet = NULL; logEreignis("ton_nicht_moeglich", NULL); return; }
  for (int i = 0; i < TON_PUFFER; i++) { memset(&tonKopf[i], 0, sizeof tonKopf[i]); tonKopf[i].lpData = (LPSTR)tonDaten[i]; tonKopf[i].dwBufferLength = sizeof tonDaten[i];
    waveOutPrepareHeader(tonGeraet, &tonKopf[i], sizeof(WAVEHDR)); tonKopf[i].dwFlags |= WHDR_DONE; }
  for (int i = 0; i < 2; i++) { memset(tonDaten[i], 0, sizeof tonDaten[i]); tonKopf[i].dwFlags &= ~WHDR_DONE; waveOutWrite(tonGeraet, &tonKopf[i], sizeof(WAVEHDR)); } // kleines Polster
  tonNaechster = 2; logEreignis("ton_an", NULL);
}
static void tonBild(void) {
  if (!tonGeraet) return;
  WAVEHDR* k = &tonKopf[tonNaechster];
  if (!(k->dwFlags & WHDR_DONE)) { tonVerworfen++; return; } // Wiedergabe hinkt: dieses Bild auslassen
  snes_setSamples(snes, tonDaten[tonNaechster], TON_PRO_BILD);
  k->dwFlags &= ~WHDR_DONE; waveOutWrite(tonGeraet, k, sizeof(WAVEHDR));
  tonNaechster = (tonNaechster + 1) % TON_PUFFER;
}
static void tonEnde(void) {
  if (!tonGeraet) return;
  waveOutReset(tonGeraet);
  for (int i = 0; i < TON_PUFFER; i++) waveOutUnprepareHeader(tonGeraet, &tonKopf[i], sizeof(WAVEHDR));
  waveOutClose(tonGeraet); tonGeraet = NULL;
  char z[48]; snprintf(z, sizeof z, "\"ausgelassen\":%d", tonVerworfen); logEreignis("ton_aus", z);
}
static int warten;
// echter Zufall (Windows-Kryptozufall), nicht rand()/Zeit
static unsigned echterZufall(void) {
  typedef BOOLEAN(WINAPI* RtlGen)(PVOID, ULONG); static RtlGen gen; unsigned z = 0;
  if (!gen) { HMODULE a = LoadLibraryW(L"advapi32.dll"); if (a) gen = (RtlGen)GetProcAddress(a, "SystemFunction036"); }
  if (!gen || !gen(&z, sizeof z)) { LARGE_INTEGER q; QueryPerformanceCounter(&q); z = (unsigned)(q.QuadPart ^ (q.QuadPart >> 21) ^ GetCurrentProcessId()); }
  return z;
}
static void zufallVorlauf(unsigned* paare, unsigned* vor) {
  unsigned z = echterZufall();
  // Deluxe wuerfelt aus dem Stand (gleicher Stand -> gleiches Ergebnis): nur unsichtbare Bilder, 0..1023, keine Cursorbewegung.
  if (strcmp(P->kurz, "iss")) { *paare = 0; *vor = z & 1023; bilder((int)*vor); return; }
  *paare = z & 31; *vor = (z >> 5) & 63;
  for (unsigned i = 0; i < *paare; i++) { setzeTasten(T_D); bilder(2); setzeTasten(0); bilder(6); setzeTasten(T_U); bilder(2); setzeTasten(0); bilder(6); }
  bilder((int)*vor);
} static DWORD elternPid;
static const Profil* testProfil(void) { wchar_t k[16] = L"iss"; GetEnvironmentVariableW(L"MW_PROFIL", k, 16); const Profil* q = profilZuKurz(k); return q ? q : &PROFILE[PROFILE_N - 1]; }
static uint8_t* standMerken(int* n) { *n = snes_saveState(snes, NULL); uint8_t* s = (uint8_t*)malloc(*n); if (s) snes_saveState(snes, s); return s; }
static void bildHolen(uint8_t* ziel);
static void bmpSchreiben(const wchar_t* pfad) {
  static uint8_t b[MW_BILD_BYTES]; bildHolen(b); FILE* f = _wfopen(pfad, L"wb"); if (!f) return;
  uint32_t groesse = 54 + MW_BILD_BYTES; uint8_t k[54] = {'B', 'M'}; memcpy(k + 2, &groesse, 4); k[10] = 54; k[14] = 40;
  int32_t br = MW_BREITE, ho = -MW_HOEHE; memcpy(k + 18, &br, 4); memcpy(k + 22, &ho, 4); k[26] = 1; k[28] = 32;
  fwrite(k, 1, 54, f); fwrite(b, 1, MW_BILD_BYTES, f); fclose(f);
}

// ---------------------------------------------------------------- selbsttest (kopflos)
static int selbsttest(void) {
  int rc = vorbereiten(); if (rc) { fprintf(stderr, "Vorbereitung fehlgeschlagen (%d)\n", rc); return rc; }
  int sz = snes_saveState(snes, NULL); uint8_t* start = (uint8_t*)malloc(sz); snes_saveState(snes, start);
  // Erwartung aus den Bildbelegen (Anzeige oben im ISS-Spiel: linkes Team zuerst), je Version im Profil.
  const Weg* wege = P->wege;
  printf("Version %s\n", P->name);
  int fehler = 0;
  for (int w = 0; w < P->wegeN; w++) {
    snes_loadState(snes, start, sz); Verlauf v; memset(&v, 0, sizeof v); v.wahl = -1;
    int t = 0;
    for (; t < P->testVorA + wege[w].vorlauf; t++) { bilder(1); verfolge(&v); }
    setzeTasten(T_A); bilder(2); setzeTasten(0); for (int i = 0; i < P->testNachA; i++) { bilder(1); verfolge(&v); }
    for (int i = 0; i < wege[w].zeilenRunter; i++) { setzeTasten(T_D); bilder(2); setzeTasten(0); for (int k = 0; k < 18; k++) { bilder(1); verfolge(&v); } }
    if (wege[w].zweitesA) { setzeTasten(T_A); bilder(2); setzeTasten(0); }
    int k = 0; for (; k < 3000 && !v.fertig; k++) { bilder(1); verfolge(&v); }
    MwErgebnis e; int ok = auswerten(&v, &e);
    int passt = ok && e.gewinner == wege[w].gewinner && e.anstoss == wege[w].anstoss && e.links == wege[w].links && e.wahl == 0;
    printf("%-18s %s  gewinner=%d anstoss=%d links=%d (erwartet %d/%d/%d) ende_nach=%d roh: anstoss=%d zeile=%d seite1p=%d\n", wege[w].name,
      passt ? "OK  " : "FEHL", ok ? e.gewinner : -1, ok ? e.anstoss : -1, ok ? e.links : -1, wege[w].gewinner, wege[w].anstoss, wege[w].links, k, v.anstoss, v.zeile, v.seiteVon1P);
    if (!passt) fehler++;
  }
  free(start);
  char z[64]; snprintf(z, sizeof z, "\"version\":\"%s\",\"fehler\":%d", P->kurz, fehler); logEreignis("selbsttest", z);
  return fehler ? 30 : 0;
}

// ---------------------------------------------------------------- zufalltest (kopflos, nur Entwicklung)
// Muenzseite je Vorlauf (0..63 Bilder) und Tastenbild (A nach T Bildern), Spieler waehlt immer Kopf.
// Muenze = Kopf, wenn 1P gewinnt (Wahl Kopf), sonst Zahl. Ausgabe: CSV-Zeilen + Summen.
static int muenzeSimulieren(const uint8_t* st, int sz, int vor, int tbild, int wahlZahl, int* gewinner) {
  snes_loadState(snes, st, sz); bilder(vor); Verlauf v; memset(&v, 0, sizeof v); v.wahl = -1;
  if (wahlZahl) { setzeTasten(T_D); bilder(2); setzeTasten(0); bilder(8); }
  for (int i = 0; i < tbild; i++) bilder(1);
  setzeTasten(T_A); bilder(2); setzeTasten(0);
  // Gewinner erst nach 60 weiteren Bildern ablesen: im ersten Bild mit Wurf 4 steht im Seitenwahl-Feld noch ein alter Wert
  // (wie die echte Szene: dort zaehlt der letzte Wert der Phase 1).
  int nach = -1; for (int i = 0; i < 2500; i++) { bilder(1); verfolge(&v); if (v.gewinner && nach < 0) nach = 0; if (nach >= 0 && ++nach > 60) break; if (v.gesehenPhase3) break; }
  *gewinner = v.gewinner; if (!v.gewinner) return -1;
  int wahl = v.wahl < 0 ? wahlZahl : v.wahl;
  return v.gewinner == 1 ? wahl : 1 - wahl; // 0 Kopf, 1 Zahl
}

// zufalltest2: N Wuerfe mit dem echten Zufallsvorlauf (wie in der Szene), Wahl abwechselnd Kopf/Zahl, A nach zufaelligem Bild
static int zufalltest2(int n) {
  int rc = vorbereiten(); if (rc) return rc;
  int sz = snes_saveState(snes, NULL); uint8_t* st = (uint8_t*)malloc(sz); snes_saveState(snes, st);
  int kopf = 0, zahl = 0, ohne = 0, gew1 = 0;
  printf("nr,paare,bilder,wahl,muenze,gewinner\n");
  for (int i = 0; i < n; i++) {
    snes_loadState(snes, st, sz); unsigned paare, vor; zufallVorlauf(&paare, &vor);
    int sz2 = snes_saveState(snes, NULL); uint8_t* s2 = (uint8_t*)malloc(sz2); snes_saveState(snes, s2);
    int g = 0; int m = muenzeSimulieren(s2, sz2, 0, (int)(echterZufall() % 150), i & 1, &g); free(s2);
    printf("%d,%u,%u,%s,%s,%d\n", i, paare, vor, (i & 1) ? "zahl" : "kopf", m == 0 ? "kopf" : m == 1 ? "zahl" : "?", g); fflush(stdout);
    if (m == 0) kopf++; else if (m == 1) zahl++; else ohne++; if (g == 1) gew1++;
  }
  printf("SUMME kopf=%d zahl=%d ohne=%d spieler1_gewinnt=%d von %d\n", kopf, zahl, ohne, gew1, n);
  free(st); return 0;
}




// palette (nur Entwicklung, Ausgabe nur in einen Arbeitsordner ausserhalb der Mod): Szene mit ROM-Teamnummern nr1/nr2,
// danach N Bilder mit BMP und CGRAM-Abzug je Schritt -> Vergleich, welche Farbeintraege zu welchem Team gehoeren.
static void farbenAusText(const char* s) { farbeN = 0; while (s && *s && farbeN < 64) { int i; unsigned rgb; if (sscanf(s, "%d=%x", &i, &rgb) != 2) break;
    farbeIdx[farbeN] = (uint8_t)i; farbeWert[farbeN++] = (uint16_t)(((rgb >> 19) & 31) | (((rgb >> 11) & 31) << 5) | (((rgb >> 3) & 31) << 10)); s = strchr(s, ','); if (s) s++; } }
static int palettentest(const wchar_t* basis, int schritte) {
  int rc = vorbereiten(); if (rc) return rc;
  { char f[1024] = ""; GetEnvironmentVariableA("MW_FARBEN", f, sizeof f); farbenAusText(f); }
  { char f[64] = ""; if (GetEnvironmentVariableA("MW_TRIKOTS", f, sizeof f)) { int l[3], r[3]; // Test: "RRGGBB,RRGGBB,RRGGBB,RRGGBB,RRGGBB,RRGGBB"
      if (sscanf(f, "%x,%x,%x,%x,%x,%x", &l[0], &l[1], &l[2], &r[0], &r[1], &r[2]) == 6) trikotsSetzen(l, r); } }
  farbenAb = 1;
  for (int k = 0; k < schritte; k++) {
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%s-%02d.bmp", basis, k); bmpSchreiben(p);
    swprintf(p, MAX_PATH, L"%s-%02d.cgram", basis, k); FILE* f = _wfopen(p, L"wb"); if (f) { fwrite(snes->ppu->cgram, 2, 256, f); fclose(f); }
    { char a[8] = "1"; GetEnvironmentVariableA("MW_A", a, 8); if (k == atoi(a)) { setzeTasten(T_A); bilder(2); setzeTasten(0); } }
    { char j[8] = ""; GetEnvironmentVariableA("MW_JEDES", j, 8); if (j[0]) { bilder(1); continue; } }  // Entwicklung: jedes Bild einzeln
    bilder(60);
  }
  return 0;
}


// ---------------------------------------------------------------- Pad (XInput, ohne Fokus)
typedef struct { DWORD paket; WORD tasten; BYTE lt, rt; SHORT lx, ly, rx, ry; } XStand;
typedef DWORD(WINAPI* XGet)(DWORD, XStand*);
static XGet xget;
static int padTasten(void) {
  if (!xget) return 0;
  int m = 0;
  for (DWORD i = 0; i < 4; i++) {
    XStand s; if (xget(i, &s) != 0) continue;
    if (s.tasten & 0x0001 || s.ly > 16000) m |= T_U;
    if (s.tasten & 0x0002 || s.ly < -16000) m |= T_D;
    if (s.tasten & 0x1000) m |= T_A;     // Xbox A / PS Kreuz = bestaetigen
    if (s.tasten & 0x2000) m |= T_B;
    if (s.tasten & 0x0010) m |= T_START;
  }
  return m;
}

// ---------------------------------------------------------------- Vorschaufenster (nur Entwicklung)
static HWND fenster; static int fensterTasten;
static LRESULT CALLBACK fensterProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
  if (m == WM_KEYDOWN || m == WM_KEYUP) {
    int bit = w == VK_UP ? T_U : w == VK_DOWN ? T_D : w == VK_RETURN ? T_A : w == VK_SPACE ? T_A : w == VK_BACK ? T_B : 0;
    if (m == WM_KEYDOWN) fensterTasten |= bit; else fensterTasten &= ~bit; return 0;
  }
  return DefWindowProcW(h, m, w, l);
}
static void fensterZeichnen(const uint8_t* bgra) {
  if (!fenster) return; HDC dc = GetDC(fenster); RECT r; GetClientRect(fenster, &r);
  BITMAPINFO bi; memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = MW_BREITE; bi.bmiHeader.biHeight = -MW_HOEHE;
  bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
  SetStretchBltMode(dc, COLORONCOLOR);
  StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, MW_BREITE, MW_HOEHE, bgra, &bi, DIB_RGB_COLORS, SRCCOPY); ReleaseDC(fenster, dc);
}

// ---------------------------------------------------------------- szene
static void bildHolen(uint8_t* ziel) {
  snes_setPixels(snes, pixel);
  for (int y = 0; y < MW_HOEHE; y++) for (int x = 0; x < MW_BREITE; x++) {
    // LakeSnes-Puffer: 512x480, jede SNES-Zeile doppelt, sichtbares Bild (224 Zeilen) ab Zeile 16.
    // Vorher Zeile y statt 16+2y gelesen -> nur obere Bildhaelfte, senkrecht gestreckt (Pad-Test 18.12. 13:36).
    const uint8_t* q = pixel + ((size_t)(16 + 2 * y) * 512 + x * 2) * 4; uint8_t* z = ziel + ((size_t)y * MW_BREITE + x) * 4;
    z[0] = q[0]; z[1] = q[1]; z[2] = q[2]; z[3] = 255;
  }
}
static int szene(int mitFenster, int automatisch) {
  HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(MwGeteilt), MW_MAP_NAME);
  if (!map) { logEreignis("kein_geteilter_speicher", NULL); return 40; }
  MwGeteilt* g = (MwGeteilt*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MwGeteilt));
  if (!g) { CloseHandle(map); return 41; }
  g->magic = MW_MAGIC; g->version = 1; g->abbrechen = 0; g->fehler = 0; g->bildfolge = 0;
  memset(&g->ergebnis, 0, sizeof g->ergebnis); g->ergebnis.wahl = -1;
  herzschlagZeiger = &g->herzschlag; g->herzschlag = GetTickCount();
  int rc = vorbereiten();
  if (rc) { g->fehler = rc; g->zustand = MW_FEHLER; logEreignis("szene_nicht_moeglich", NULL); UnmapViewOfFile(g); CloseHandle(map); return rc; }
  if (warten) {
    // Vorab-Modus (DLL startet den Helfer, sobald die Teams feststehen): beide Reihenfolgen vorbereiten,
    // dann auf das Startzeichen warten. reserviert[0] = los (1 = Heim ist 1P, 2 = Gast ist 1P), [1] = bereit, [2] = automatisch.
    g->zustand = MW_LEER; g->herzschlag = GetTickCount(); g->reserviert[1] = 0;
    // Festes Teampaar: der Szenen-Stand der ROM wie eingerichtet; die Farben kommen beim Startzeichen.
    int nA = 0; uint8_t* sA = NULL; ladeSpielstand(); sA = standMerken(&nA);
    HANDLE eltern = elternPid ? OpenProcess(SYNCHRONIZE, FALSE, elternPid) : NULL;
    g->reserviert[1] = 1; logEreignis("bereit_wartet", NULL);
    int los = 0; DWORD seit = GetTickCount();
    while (!los) {
      g->herzschlag = GetTickCount();
      if (g->abbrechen) { logEreignis("abgebrochen_beim_warten", NULL); g->zustand = MW_FEHLER; g->fehler = 53; UnmapViewOfFile(g); CloseHandle(map); return 53; }
      if (eltern && WaitForSingleObject(eltern, 0) == WAIT_OBJECT_0) { logEreignis("fl_beendet", NULL); UnmapViewOfFile(g); CloseHandle(map); return 54; }
      if (GetTickCount() - seit > 3u * 3600u * 1000u) { logEreignis("warten_zu_lange", NULL); UnmapViewOfFile(g); CloseHandle(map); return 55; }
      los = ((volatile uint32_t*)g->reserviert)[0]; if (los != 1 && los != 2) { los = 0; Sleep(20); }
    }
    if (eltern) CloseHandle(eltern);
    snes_loadState(snes, sA, nA);
    { volatile uint32_t* r = (volatile uint32_t*)g->reserviert; // [3] gueltig, [4..6] Heim T/H/S, [7..9] Gast
      if (r[3] == 1) { int heim[3] = {(int)r[4], (int)r[5], (int)r[6]}, gast[3] = {(int)r[7], (int)r[8], (int)r[9]};
        if (los == 2) trikotsSetzen(gast, heim); else trikotsSetzen(heim, gast); farbenAb = 1; } // links = 1P = Team des Spielers
      else logEreignis("trikotfarben_fehlen_originalfarben", NULL); }
    if (((volatile uint32_t*)g->reserviert)[2]) automatisch = 1;
    { char z[48]; snprintf(z, sizeof z, "\"los\":%d,\"auto\":%d", los, automatisch); logEreignis("los", z); }
  }
  // Zufall: ISS wuerfelt die Muenze nicht pro Bild, sondern bei Cursorbewegungen (Messung 18.12.: 512 Wuerfe mit 0..63 Bildern
  // Vorlauf und 8 Tastenzeitpunkten -> immer dieselbe Seite; mit Runter/Hoch davor -> andere Seite).
  // Darum vor der Szene unsichtbar eine echte Zufallszahl von Runter/Hoch-Paaren (Cursor endet wieder oben) plus 0..63 Bilder.
  { unsigned paare = 0, vor = 0; zufallVorlauf(&paare, &vor);
    char zz[64]; snprintf(zz, sizeof zz, "\"paare\":%u,\"bilder\":%u", paare, vor); logEreignis("zufallsvorlauf", zz); }
  HMODULE xl = LoadLibraryW(L"xinput1_4.dll"); if (!xl) xl = LoadLibraryW(L"xinput9_1_0.dll");
  if (xl) xget = (XGet)GetProcAddress(xl, "XInputGetState");
  if (mitFenster) {
    WNDCLASSW wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = fensterProc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"FL27Muenzwurf";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); RegisterClassW(&wc);
    RECT r = {0, 0, MW_BREITE * 3, MW_HOEHE * 3}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    fenster = CreateWindowW(L"FL27Muenzwurf", L"Muenzwurf - Vorschau", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
  }
  timeBeginPeriod(1);
  LARGE_INTEGER fq, t0, jetzt; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
  srand((unsigned)(t0.QuadPart ^ GetCurrentProcessId()));
  int autoDruck = 380 + rand() % 120, autoWahl = 0; // Auto: zufaelliger Zeitpunkt -> zufaelliger Wurf
  Verlauf v; memset(&v, 0, sizeof v); v.wahl = -1;
  if (!automatisch) tonStart(); // ROM-Ton nur bei echter Szene (nie in automatischen Probelaeufen)
  g->herzschlag = GetTickCount(); g->zustand = MW_LAEUFT;
  { char z[64]; snprintf(z, sizeof z, "\"auto\":%s,\"version\":\"%s\"", automatisch ? "true" : "false", P->kurz); logEreignis("szene_start", z); }
  long bild = 0; int nachlauf = -1; int altTasten = 0;
  const double bildDauer = 1.0 / 50.0; // PAL
  for (;;) {
    if (mitFenster) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) { g->abbrechen = 1; } TranslateMessage(&m); DispatchMessageW(&m); } }
    if (g->abbrechen) { logEreignis("abgebrochen", NULL); g->zustand = MW_FEHLER; g->fehler = 50; break; }
    int t = 0;
    if (automatisch) {
      if (bild == autoDruck || bild == autoDruck + 1) t = T_A;
      // Gewinnerwahl: nach kurzer Pause bestaetigen (ISS: Menue erscheint schon in Phase 1, sobald das Ergebnis sichtbar ist)
      if ((v.phaseAlt == 2 || (v.phaseAlt == 1 && v.ergebnisSichtbar)) && autoWahl++ % 45 == 30) t = T_A;
      // Deluxe: gewinnt 1P, bleibt die Phase bis zur Wahl auf 1 (Messlauf mod2) -> nach dem Wurf regelmaessig bestaetigen
      else if (v.gesehenPhase1 && bild > autoDruck + 300 && autoWahl++ % 45 == 30) t = T_A;
    } else {
      t = padTasten() | fensterTasten;
      // Diagnose (ereignisbasiert): jede Tastenaenderung am Pad, hoechstens 120 je Szene
      static int tastenLog = 0, tastenAlt = 0;
      if (t != tastenAlt && tastenLog < 120) { tastenLog++; char z[64]; snprintf(z, sizeof z, "\"bild\":%ld,\"tasten\":%d", bild, t); logEreignis("pad", z); }
      tastenAlt = t;
    }
    // nur Tasten, die die Szene braucht; Start wird nie weitergegeben (wuerde ISS pausieren)
    t &= (T_U | T_D | T_A | T_B);
    setzeTasten(t); altTasten = t;
    bildLauf(); bild++; tonBild();
    { int phVor = v.phaseAlt; verfolge(&v);
      if (v.phaseAlt != phVor) { char z[160]; snprintf(z, sizeof z, "\"bild\":%ld,\"phase\":%d,\"zeile\":%d,\"seite\":%d,\"ende_wert\":%d", bild, v.phaseAlt, v.zeile, v.seiteVon1P, P->endeAdr >= 0 ? ram16((uint32_t)P->endeAdr) : -1); logEreignis("phase", z); } }
    g->bildfolge++; bildHolen(g->bild); g->bildfolge++;
    g->herzschlag = GetTickCount();
    if (mitFenster) fensterZeichnen(g->bild);
    if (v.fertig && nachlauf < 0) nachlauf = 0;
    if (nachlauf >= 0 && ++nachlauf > 2) break;
    if (bild > 50 * 180) { char z[200]; snprintf(z, sizeof z, "\"phase\":%d,\"zeile\":%d,\"seite\":%d,\"gewinner\":%d,\"gesehen1\":%d,\"gesehen23\":%d,\"ende_wert\":%d",
      v.phaseAlt, v.zeile, v.seiteVon1P, v.gewinner, v.gesehenPhase1, v.gesehenPhase3, P->endeAdr >= 0 ? ram16((uint32_t)P->endeAdr) : -1); logEreignis("zeitueberschreitung", z); g->fehler = 51; break; }
    // Taktung 50 Hz
    double ziel = bild * bildDauer;
    for (;;) { QueryPerformanceCounter(&jetzt); double s = (double)(jetzt.QuadPart - t0.QuadPart) / fq.QuadPart; if (s >= ziel) break; if (ziel - s > 0.002) Sleep(1); }
  }
  (void)altTasten;
  tonEnde();
  timeEndPeriod(1);
  MwErgebnis e;
  if (!g->fehler && auswerten(&v, &e)) { g->ergebnis = e; g->zustand = MW_FERTIG; ergebnisSpeichern(&e); rc = 0; }
  else { if (!g->fehler) g->fehler = 52; g->zustand = MW_FEHLER; logEreignis("kein_ergebnis", NULL); rc = g->fehler; }
  if (mitFenster && fenster) DestroyWindow(fenster);
  Sleep(1500); // DLL hat Zeit, das Ergebnis zu lesen
  UnmapViewOfFile(g); CloseHandle(map);
  return rc;
}

static int pruefen(void) {
  const Profil* aktiv = aktivesProfil(); int ok = 0;
  printf("{\"aktiv\":\"%s\",\"versionen\":[", aktiv ? aktiv->kurz : "");
  for (int i = 0; i < PROFILE_N; i++) {
    P = &PROFILE[i]; wchar_t rom[MAX_PATH]; char sha[41] = {0}; int hatRom = romPfadLesen(rom), lesbar = 0, erlaubt = 0;
    if (hatRom) { long n = 0; uint8_t* d = ladeRomDaten(rom, &n); if (d) { lesbar = 1; sha1Hex(d, (size_t)n, sha); free(d); erlaubt = profilZuSha(sha) == P; } }
    wchar_t p[MAX_PATH]; profilDatei(p, P, L"szene", L"state"); int stand = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
    printf("%s{\"version\":\"%s\",\"rom\":%s,\"lesbar\":%s,\"erlaubt\":%s,\"spielstand\":%s}", i ? "," : "", P->kurz,
      hatRom ? "true" : "false", lesbar ? "true" : "false", erlaubt ? "true" : "false", stand ? "true" : "false");
    if (erlaubt && stand) ok = 1;
  }
  printf("]}\n"); P = NULL;
  return ok ? 0 : 21;
}

// ---------------------------------------------------------------- suchen (automatisch, ohne Pfadabfrage)
// Sucht (seit 18.12. spaet) in <FL>\roms, im FL-Hauptordner selbst und in <FL>\..\roms, je samt Unterordnern bis 3 Ebenen,
// nach .sfc/.smc und ZIPs mit solchen Dateien. Verknuepfte Ordner (Junctions/Links) werden uebersprungen, damit es schnell bleibt.
// Erkennung nur per SHA-1 (Dateiname egal). Die erste passende ROM wird eingerichtet. Nichts wird kopiert oder entpackt abgelegt.
// Sucht die unterstuetzte ROM (nur ISS Europa): der erste gueltige Treffer zaehlt.
typedef struct { wchar_t treffer[PROFILE_N][MAX_PATH * 2]; int gesehen, gefunden; } Suche;
static int pruefeRom(const uint8_t* d, long n) { // 0 = unbekannt, sonst Profil-Index + 1
  if (n % 1024 == 512 && n > 512) { d += 512; n -= 512; }
  char sha[41]; sha1Hex(d, (size_t)n, sha); const Profil* q = profilZuSha(sha); return q ? (int)(q - PROFILE) + 1 : 0;
}
static void trefferMerken(Suche* s, int idx, const wchar_t* pfad) { if (!idx || s->treffer[idx - 1][0]) return; wcsncpy(s->treffer[idx - 1], pfad, MAX_PATH * 2 - 1); s->gefunden++; }
typedef struct { Suche* s; const wchar_t* zip; } ZipKand;
static int zipKandFn(const char* name, const uint8_t* zip, long zn, uint32_t lokal, uint32_t gepackt, uint32_t groesse, int methode, void* ctx) {
  ZipKand* k = (ZipKand*)ctx; if (!endetAuf(name, ".sfc") && !endetAuf(name, ".smc")) return 0;
  if (groesse < 256 * 1024 || groesse > 8 * 1024 * 1024) return 0;
  k->s->gesehen++; long n = 0; uint8_t* d = zipEintragLesen(zip, zn, lokal, gepackt, groesse, methode, &n); if (!d) return 0;
  int idx = pruefeRom(d, n); free(d);
  if (idx) { wchar_t wn[260], tr[MAX_PATH * 2]; MultiByteToWideChar(CP_UTF8, 0, name, -1, wn, 260); swprintf(tr, MAX_PATH * 2, L"%s|%s", k->zip, wn); trefferMerken(k->s, idx, tr); }
  return k->s->gefunden >= PROFILE_N;
}
#define SUCH_TIEFE 3
static void sucheOrdner(const wchar_t* ordner, int tiefe, Suche* s) {
  if (s->gefunden >= PROFILE_N || tiefe > SUCH_TIEFE) return;
  wchar_t muster[MAX_PATH]; swprintf(muster, MAX_PATH, L"%s\\*", ordner);
  WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW(muster, &f); if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
    wchar_t voll[MAX_PATH]; if (swprintf(voll, MAX_PATH, L"%s\\%s", ordner, f.cFileName) < 0) continue;
    if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (!(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) sucheOrdner(voll, tiefe + 1, s); continue; }
    const wchar_t* e = wcsrchr(f.cFileName, L'.'); if (!e) continue;
    if (f.nFileSizeHigh || f.nFileSizeLow > 32u * 1024 * 1024) continue;
    if (!_wcsicmp(e, L".sfc") || !_wcsicmp(e, L".smc")) {
      s->gesehen++; long n = 0; uint8_t* d = ladeDatei(voll, &n); if (!d) continue;
      int idx = pruefeRom(d, n); free(d); trefferMerken(s, idx, voll);
    } else if (!_wcsicmp(e, L".zip")) {
      long n = 0; FILE* fz = _wfopen(voll, L"rb"); if (!fz) continue; fseek(fz, 0, SEEK_END); n = ftell(fz); fclose(fz);
      if (n <= 0 || n > 16 * 1024 * 1024) continue;  // ROM-ZIPs sind klein; grosse Mod-ZIPs im FL-Ordner nicht lesen
      uint8_t* d = (uint8_t*)malloc(n); fz = _wfopen(voll, L"rb"); int gelesen = fz && fread(d, 1, n, fz) == (size_t)n; if (fz) fclose(fz);
      if (gelesen) { ZipKand k = {s, voll}; zipDurchgehen(d, n, zipKandFn, &k); } free(d);
    }
  } while (s->gefunden < PROFILE_N && FindNextFileW(h, &f));
  FindClose(h);
}
static int suchen(const wchar_t* fl) {
  Suche s; memset(&s, 0, sizeof s);
  wchar_t voll[MAX_PATH]; if (!GetFullPathNameW(fl, MAX_PATH, voll, NULL)) wcscpy(voll, fl);
  size_t l = wcslen(voll); while (l > 3 && (voll[l - 1] == L'\\' || voll[l - 1] == L'/')) voll[--l] = 0;
  wchar_t o1[MAX_PATH], o2[MAX_PATH]; swprintf(o1, MAX_PATH, L"%s\\roms", voll);
  wcscpy(o2, voll); wchar_t* sl = wcsrchr(o2, L'\\'); if (sl) { *sl = 0; wcscat(o2, L"\\roms"); } else o2[0] = 0;
  sucheOrdner(o1, 0, &s);                                    // 1. <FL>\roms (eigener Ordner)
  if (s.gefunden < PROFILE_N) sucheOrdner(voll, 0, &s);      // 2. FL-Hauptordner samt Unterordnern
  if (s.gefunden < PROFILE_N && o2[0]) sucheOrdner(o2, 0, &s); // 3. <FL>\..\roms (wie bisher)
  char z[64]; snprintf(z, sizeof z, "\"geprueft\":%d,\"gefunden\":%d", s.gesehen, s.gefunden); logEreignis("rom_suche", z);
  if (!s.gefunden) { printf("{\"gefunden\":false,\"geprueft\":%d}\n", s.gesehen); return 21; }
  // Jede gefundene ROM einrichten (eigener Emulator je ROM). Schon eingerichtete Versionen mit gleichem Pfad bleiben, wie sie sind.
  int fehler = 0, neu = 0; static char aus[MAX_PATH * 8]; int al = snprintf(aus, sizeof aus, "{\"gefunden\":true,\"geprueft\":%d,\"roms\":[", s.gesehen);
  for (int i = 0, erst = 1; i < PROFILE_N; i++) {
    if (!s.treffer[i][0]) continue;
    wchar_t st[MAX_PATH], rp[MAX_PATH], alt[MAX_PATH * 2] = L""; profilDatei(st, &PROFILE[i], L"szene", L"state"); profilDatei(rp, &PROFILE[i], L"rom-pfad", L"txt");
    FILE* f = _wfopen(rp, L"r, ccs=UTF-8"); if (f) { if (fgetws(alt, MAX_PATH * 2, f)) { if (alt[0] == 0xFEFF) memmove(alt, alt + 1, wcslen(alt) * sizeof(wchar_t)); size_t m = wcslen(alt); while (m && (alt[m-1] == L'\n' || alt[m-1] == L'\r')) alt[--m] = 0; } fclose(f); }
    int schon = GetFileAttributesW(st) != INVALID_FILE_ATTRIBUTES && !wcscmp(alt, s.treffer[i]);
    int rc = 0;
    if (!schon) { if (snes) { snes_free(snes); snes = NULL; } P = NULL; rc = einrichten(s.treffer[i]); if (rc) fehler++; else neu++; }
    char t[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, s.treffer[i], -1, t, sizeof t, NULL, NULL);
    for (char* c = t; *c; c++) if (*c == '\\') *c = '/';
    if (al < (int)sizeof aus) al += snprintf(aus + al, sizeof aus - al, "%s{\"version\":\"%s\",\"datei\":\"%s\",\"eingerichtet\":%s,\"neu\":%s}", erst ? "" : ",", PROFILE[i].kurz, t, rc == 0 ? "true" : "false", schon ? "false" : "true"); erst = 0;
  }
  // JSON erst am Ende als eine Zeile (einrichten() schreibt dazwischen eigene Zeilen)
  printf("%s],\"eingerichtet\":%s}\n", aus, fehler ? "false" : "true");
  return fehler ? 22 : 0;
}
// zipsha: SHA-1 eines ZIP-Eintrags (nur Entwicklung, Test des Inflate)
static int zipsha(const wchar_t* pfad) { long n = 0; uint8_t* d = ladeRomDaten(pfad, &n); if (!d) { printf("nicht lesbar\n"); return 1; }
  char sha[41]; sha1Hex(d, (size_t)n, sha); printf("%s %ld\n", sha, n); free(d); return 0; }

int wmain(int argc, wchar_t** argv) {
  if (!datenVerzeichnis()) return 2;
  if (argc >= 3 && !wcscmp(argv[1], L"einrichten")) return einrichten(argv[2]);
  if (argc >= 2 && !wcscmp(argv[1], L"selbsttest")) { if (argc >= 3 && !(P = profilZuKurz(argv[2]))) return 1; return selbsttest(); }
  if (argc >= 3 && !wcscmp(argv[1], L"waehlen")) { const Profil* q = profilZuKurz(argv[2]); if (!q) return 1; P = q; wchar_t p[MAX_PATH]; profilDatei(p, q, L"szene", L"state");
    if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) { fprintf(stderr, "Version nicht eingerichtet.\n"); return 22; } return aktivSetzen(q) ? 0 : 12; }
  if (argc >= 2 && !wcscmp(argv[1], L"pruefen")) return pruefen();
  if (argc >= 3 && !wcscmp(argv[1], L"suchen")) return suchen(argv[2]);
  if (argc >= 3 && !wcscmp(argv[1], L"zipsha")) return zipsha(argv[2]);
  if (argc >= 3 && !wcscmp(argv[1], L"zufalltest2")) { P = testProfil(); return zufalltest2(_wtoi(argv[2])); }
  if (argc >= 5 && !wcscmp(argv[1], L"palette")) { if (!(P = profilZuKurz(argv[2]))) return 1; return palettentest(argv[3], _wtoi(argv[4])); }
  if (argc >= 2 && !wcscmp(argv[1], L"szene")) {
    int f = 0, a = 0; for (int i = 2; i < argc; i++) { if (!wcscmp(argv[i], L"--fenster")) f = 1; if (!wcscmp(argv[i], L"--auto")) a = 1;
      if (!wcscmp(argv[i], L"--rom") && i + 1 < argc && !(P = profilZuKurz(argv[++i]))) return 1;
      if (!wcscmp(argv[i], L"--warten")) warten = 1;
      if (!wcscmp(argv[i], L"--eltern") && i + 1 < argc) elternPid = (DWORD)_wtoi(argv[++i]); }
    return szene(f, a);
  }
  fprintf(stderr, "Aufruf: muenzwurf-emu.exe einrichten ROM | szene [--fenster] [--auto] [--rom iss] [--warten --eltern PID] | selbsttest [iss] | waehlen iss | pruefen\n");
  return 1;
}
