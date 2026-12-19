// Gemeinsames Protokoll zwischen muenzwurf-emu.exe (Hilfsprogramm) und der FL-DLL.
// Enthaelt KEINE ROM-Daten. Bilder entstehen nur zur Laufzeit im geteilten Speicher.
#pragma once
#include <stdint.h>

#define MW_MAP_NAME     L"Local\\FL27MuenzwurfV2"  /* V2: 256x224 (sichtbares SNES-Bild) */
#define MW_MAGIC        0x31574D46u /* 'FMW1' */
#define MW_BREITE       256
#define MW_HOEHE        224
#define MW_BILD_BYTES   (MW_BREITE * MW_HOEHE * 4)

enum MwZustand {
  MW_LEER = 0,        // noch nichts
  MW_LAEUFT = 1,      // Szene laeuft, Bilder kommen
  MW_FERTIG = 2,      // Ergebnis steht fest
  MW_FEHLER = 3,      // Abbruch, FL laeuft normal weiter
  MW_TEXTWAHL = 4     // ohne ROM: nur schlichte Kopf/Zahl-Wahl
};

// Ergebnis aus Sicht von "Spieler 1" = Team des Nutzers (bzw. Heim, wenn niemand steuert).
typedef struct MwErgebnis {
  int32_t wahl;          // 0 = Kopf, 1 = Zahl, -1 = keine
  int32_t gewinner;      // 1 = Spieler-1-Team, 2 = Gegner
  int32_t anstoss;       // 1 = Spieler-1-Team, 2 = Gegner
  int32_t links;         // Team, das in der 1. Halbzeit auf der linken Haelfte beginnt (1/2)
  int32_t quelle;        // 1 = echte ISS-Szene, 2 = Textwahl, 3 = Zufall (Fehler/aus)
} MwErgebnis;

typedef struct MwGeteilt {
  uint32_t magic;
  uint32_t version;              // 1
  volatile int32_t zustand;      // MwZustand
  volatile int32_t fehler;       // Fehlercode (0 = keiner)
  volatile uint32_t bildfolge;   // wird nach jedem fertigen Bild erhoeht (gerade = stabil)
  volatile uint32_t herzschlag;  // GetTickCount des Hilfsprogramms
  volatile uint32_t dll_herzschlag;
  volatile int32_t abbrechen;    // DLL -> Hilfsprogramm: 1 = sofort beenden
  MwErgebnis ergebnis;
  uint32_t reserviert[16];
  uint8_t bild[MW_BILD_BYTES];   // BGRA, 256x224 (Anzeige 4:3)
} MwGeteilt;
