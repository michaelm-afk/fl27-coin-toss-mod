// Anstoss-Regel der Muenzwurf-Mod (31.12.2026).
// Die Muenze bestimmt nur den Anstoss zu BEGINN einer Halbzeit. Jeder andere Anstoss (nach einem Tor) bleibt so, wie FL ihn setzt.
//
// FL-Periode (Spielobjekt +0x1168): 0 vor dem Anpfiff, 1 = 1. Halbzeit, 2 = Halbzeitpause, 3 = 2. Halbzeit,
// danach Verlaengerung/Ende (Protokolle zeigen 8 = Schlusspfiff, 9 = nach dem Spiel).
// Messungen 18.12. (Standard-Art 1 = Anstoss, Haken auf die Standard-Kopie, die FL in jedem Bild aufruft):
//  - der Anstoss der 1. Halbzeit steht nur in Periode 0, der der 2. Halbzeit nur in Periode 2;
//    mit Periode 1 bzw. 3 wechselt die Art sofort auf 2/5/7 (Ball im Spiel bzw. anderer Standard).
//  - Ein Anstoss in Periode 1 oder 3 ist immer der nach einem Tor (bis 1.1.0 wurde er in Periode 1 faelschlich ueberschrieben).
// Darum: In Periode 0 und 2 (Ball ruht, kein Tor moeglich) gilt die Muenze, in allen anderen Perioden FL.
#pragma once
#include <stdio.h>

// Team, das anstossen soll (0 Heim, 1 Gast), oder -1 = nichts aendern.
// a = Anstoss-Team der 1. Halbzeit laut Muenze (-1 = noch kein Ergebnis), ist = Team, das FL gesetzt hat.
static inline int anstossSoll(int per, int a, int ist) {
  if (a < 0 || (ist != 0 && ist != 1)) return -1;
  if (per == 0) return a;
  if (per == 2) return 1 - a;
  return -1;
}

static inline const char* anstossGrund(int per) {
  switch (per) {
    case 0: return "beginn_1hz";
    case 2: return "beginn_2hz";
    case 1: return "nach_tor_1hz";
    case 3: return "nach_tor_2hz";
    default: return "fl_periode_ab_4";
  }
}

struct AnstossSpur { int letzteArt, letztePer, letztesTeam, zeilen; int gemeldet[3]; };
static inline void anstossSpurNeu(AnstossSpur* s) { s->letzteArt = -1; s->letztePer = -99; s->letztesTeam = -1; s->zeilen = 0; s->gemeldet[0] = s->gemeldet[1] = s->gemeldet[2] = 0; }

// Fuer jede Standard-Kopie aufrufen. art = Standard-Art (1 = Anstoss), teamByte = Team-Byte der Quelle (wird bei Bedarf gesetzt).
// Protokoll: "anstoss" einmal je Anstoss (bzw. wenn sich das Team aendert), "anstoss_gesetzt" wie bisher einmal je Periode 0-2.
static inline void anstossBehandeln(AnstossSpur* s, int per, int art, unsigned char* teamByte, int a, void (*meld)(const char*, const char*)) {
  if (art == 1) {
    int ist = *teamByte, soll = anstossSoll(per, a, ist), gesetzt = 0;
    if (soll >= 0 && ist != soll) {
      *teamByte = (unsigned char)soll; gesetzt = 1;
      if (per >= 0 && per <= 2 && !s->gemeldet[per]) { s->gemeldet[per] = 1; char z[64]; snprintf(z, sizeof z, "\"periode\":%d,\"team\":%d,\"statt\":%d", per, soll, ist); meld("anstoss_gesetzt", z); }
    }
    int team = gesetzt ? soll : ist;
    if ((s->letzteArt != 1 || s->letztePer != per || s->letztesTeam != team) && s->zeilen < 200) {
      s->zeilen++; char z[160];
      snprintf(z, sizeof z, "\"periode\":%d,\"grund\":\"%s\",\"team_fl\":%d,\"team\":%d,\"gesetzt\":%d,\"muenze\":%d", per, anstossGrund(per), ist, team, gesetzt, a);
      meld("anstoss", z);
    }
    s->letztesTeam = team;
  }
  s->letzteArt = art; s->letztePer = per;
}
