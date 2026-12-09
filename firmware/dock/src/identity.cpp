#include "identity.h"
#include <Preferences.h>
#include <esp_system.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef CLOUD_API_URL
#ifdef CLOUD_INGEST_URL
#define CLOUD_API_URL ""            // v1 setups: derived from CLOUD_INGEST_URL below
#else
#define CLOUD_API_URL ""
#endif
#endif
#ifndef CLOUD_DEVICE_KEY
#define CLOUD_DEVICE_KEY ""
#endif

static char devId[33], devKey[65], apiBase[128];
static bool v2Key = false;

static void loadStr(Preferences &p, const char *k, char *out, size_t n, const char *dflt) {
  String v = p.getString(k, "");
  strlcpy(out, v.length() ? v.c_str() : dflt, n);
}

void identityBegin() {
  Preferences p;
  p.begin("ident", true);
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);   // works before Wi-Fi starts
  char dflt[24];
  snprintf(dflt, sizeof(dflt), "dock-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  loadStr(p, "id", devId, sizeof(devId), dflt);
  String k = p.getString("key", "");
  v2Key = k.length() == 32;
  strlcpy(devKey, v2Key ? k.c_str() : CLOUD_DEVICE_KEY, sizeof(devKey));
  String base = CLOUD_API_URL;
#ifdef CLOUD_INGEST_URL
  if (!base.length()) {                      // v1: ".../api/ingest" → origin
    base = CLOUD_INGEST_URL;
    int i = base.indexOf("/api/ingest");
    if (i > 0) base = base.substring(0, i);
  }
#endif
  loadStr(p, "api", apiBase, sizeof(apiBase), base.c_str());
  p.end();
  size_t n = strlen(apiBase);
  while (n && apiBase[n - 1] == '/') apiBase[--n] = 0;
}

const char *identityId() { return devId; }
const char *identityKey() { return devKey; }
const char *identityApiBase() { return apiBase; }
bool identityHasV2Key() { return v2Key; }

static void save(const char *k, const String &v) {
  Preferences p;
  p.begin("ident", false);
  p.putString(k, v);
  p.end();
  identityBegin();
}

void identitySetId(const String &id) { save("id", id); }
void identitySetKey(const String &key) { save("key", key); }
void identitySetApiBase(const String &url) { save("api", url); }

void identityPrint(Stream &s) {
  s.printf("device id  %s\n", devId);
  s.printf("device key %s\n", v2Key ? "provisioned (HMAC-signed uploads)" : (strlen(devKey) ? "v1 key from secrets.h" : "NONE: run provision.py"));
  s.printf("api        %s\n", strlen(apiBase) ? apiBase : "NONE: pair url https://...");
}
