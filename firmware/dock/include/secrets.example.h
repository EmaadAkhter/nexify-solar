// Copy this file to secrets.h (which git ignores) and fill it in.
// Wi-Fi itself is set from a phone on first boot (the "Nexify-Dock" hotspot),
// so it is not stored here.
//
// Firmware 0.2.0+: identity normally comes from provisioning, not from here.
//   python3 backend/scripts/provision.py --api https://YOUR-API --token ... --port /dev/ttyUSB0
// writes the API address and a per-device key into the dock's flash (NVS).
// The values below are only defaults for a dock that was never provisioned.
#pragma once

// Rust API (backend/). Leave "" to set it later with "pair url ...".
#define CLOUD_API_URL     ""

// v1 only (the Next.js /api/ingest route). Ignored once the dock is provisioned.
// #define CLOUD_INGEST_URL  "https://YOUR-APP.vercel.app/api/ingest"
// #define CLOUD_DEVICE_KEY  "change-me"

// Password for the setup hotspot shown on first boot (8+ characters)
#define SETUP_AP_PASSWORD "nexify2026"
