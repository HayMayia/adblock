#pragma once
// ============================================================================
//  secrets.example.h  ->  COPY THIS FILE TO secrets.h AND FILL IT IN.
//
//  List ONLY WiFi networks that YOU own or have EXPLICIT permission to use:
//  your home router, your phone's hotspot, a friend/neighbour who personally
//  gave you their password. The firmware scans the air, ranks these networks
//  by signal strength, joins the best available one, and shares that
//  connection over the portal WiFi (NAT) — with fallback to the next best.
//
//  It will NEVER try to guess, crack or "find" a password of a network you
//  were not given. Breaking into WiFi networks is illegal (India: IT Act
//  2000, ss. 43 & 66) and is not what this project does. Permission is the
//  point: if the owner gives you the password, that's authorization.
//
//  secrets.h is listed in .gitignore — never commit real passwords.
// ============================================================================

// Defined in FreeFiPortal.ino as:
//   struct KnownNet { const char* ssid; const char* pass; };   // pass "" = open network
//
// The best (strongest signal) network currently in range wins; if none is in
// range the firmware keeps scanning every 15 s.

const KnownNet KNOWN_NETS[] = {
  {"MyHomeWiFi",     "home-wifi-password"},
  {"MyPhoneHotspot", "hotspot-password"},
  // {"NeighboursWiFi", "password-they-gave-me"},   // only with the owner's blessing
};

const int KNOWN_NET_COUNT = sizeof(KNOWN_NETS) / sizeof(KNOWN_NETS[0]);
