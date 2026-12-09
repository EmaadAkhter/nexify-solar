// Copy this file to secrets.h (which git ignores) and fill it in.
// Wi-Fi itself is set from a phone on first boot (the "Nexify-Dock" hotspot),
// so it is not stored here.
#pragma once

// Cloud ingest endpoint: the web app's /api/ingest route once it is deployed (see web/README.md)
#define CLOUD_INGEST_URL  "https://YOUR-APP.vercel.app/api/ingest"
// Per-device key: the same text you put in web/supabase/schema.sql (sha256 is stored there)
#define CLOUD_DEVICE_ID   "dock-01"
#define CLOUD_DEVICE_KEY  "change-me"

// Password for the setup hotspot shown on first boot (8+ characters)
#define SETUP_AP_PASSWORD "nexify2026"
