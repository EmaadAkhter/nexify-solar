// Copy this file to secrets.h (which git ignores) and fill it in.
// Wi-Fi itself is set from a phone on first boot (the "Nexify-Dock" hotspot),
// so it is not stored here.
#pragma once

// Cloud ingest endpoint (Supabase Edge Function, see web/supabase/functions/ingest)
#define CLOUD_INGEST_URL  "https://YOUR-PROJECT.supabase.co/functions/v1/ingest"
// Per-device key, created with the SQL in web/supabase/seed.sql
#define CLOUD_DEVICE_ID   "dock-01"
#define CLOUD_DEVICE_KEY  "change-me"

// Password for the setup hotspot shown on first boot (8+ characters)
#define SETUP_AP_PASSWORD "nexify2026"
