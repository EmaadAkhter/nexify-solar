// nexify_crypto.h — the few crypto pieces both boards and the cloud agree on.
// Header-only, mbedTLS (built into the ESP32 Arduino core; libmbedtls-dev on a
// PC for the host tests).
//
// * Upload signature (dock → cloud):
//     x-sig = hex(HMAC-SHA256(device_key_ascii, "<ts>.<body>"))
//   Same as backend/crates/domain/src/auth.rs. Known vector in the host test.
// * Box pairing (dock ↔ control box): X25519 key agreement, then
//     LMK   = SHA256("nexify-lmk"   | shared | dockMac | boxMac)[0..16]
//     check = u32be(SHA256("nexify-check" | shared)[0..4]) % 10000
//   The LMK encrypts the ESP-NOW peer link; the 4-digit check code is shown
//   on the box and reported to the console so a person can compare them.
// * Command tag: HMAC-SHA256(LMK, packet without the tag)[0..8], with a
//   sequence number that must increase, so a recorded "clean now" cannot be
//   replayed.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ecp.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/bignum.h>

typedef int (*NxRng)(void *ctx, unsigned char *out, size_t len);

static inline void nxHex(const uint8_t *in, size_t n, char *out) {
  static const char *h = "0123456789abcdef";
  for (size_t k = 0; k < n; k++) { out[2 * k] = h[in[k] >> 4]; out[2 * k + 1] = h[in[k] & 15]; }
  out[2 * n] = 0;
}

// HMAC-SHA256 over the concatenation of up to three parts (any may be null).
static inline bool nxHmac(const uint8_t *key, size_t klen,
                          const uint8_t *a, size_t alen, const uint8_t *b, size_t blen,
                          const uint8_t *c, size_t clen, uint8_t out[32]) {
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  bool ok = mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1) == 0 &&
            mbedtls_md_hmac_starts(&ctx, key, klen) == 0 &&
            (!a || mbedtls_md_hmac_update(&ctx, a, alen) == 0) &&
            (!b || mbedtls_md_hmac_update(&ctx, b, blen) == 0) &&
            (!c || mbedtls_md_hmac_update(&ctx, c, clen) == 0) &&
            mbedtls_md_hmac_finish(&ctx, out) == 0;
  mbedtls_md_free(&ctx);
  return ok;
}

// x-sig for an upload. `out` gets 64 hex characters + NUL.
static inline bool nxSignUpload(const char *key, uint32_t ts, const char *body, size_t len, char out[65]) {
  char t[16];
  int tl = snprintf(t, sizeof(t), "%lu.", (unsigned long)ts);
  uint8_t mac[32];
  if (!nxHmac((const uint8_t *)key, strlen(key), (const uint8_t *)t, (size_t)tl,
              (const uint8_t *)body, len, nullptr, 0, mac)) return false;
  nxHex(mac, 32, out);
  return true;
}

static inline void nxSha256Parts(const char *label, const uint8_t *a, size_t alen,
                                 const uint8_t *b, size_t blen, const uint8_t *c, size_t clen, uint8_t out[32]) {
  mbedtls_sha256_context s;
  mbedtls_sha256_init(&s);
  mbedtls_sha256_starts_ret(&s, 0);
  mbedtls_sha256_update_ret(&s, (const uint8_t *)label, strlen(label));
  if (a) mbedtls_sha256_update_ret(&s, a, alen);
  if (b) mbedtls_sha256_update_ret(&s, b, blen);
  if (c) mbedtls_sha256_update_ret(&s, c, clen);
  mbedtls_sha256_finish_ret(&s, out);
  mbedtls_sha256_free(&s);
}

// ---- X25519 (RFC 7748), keys little-endian like every other X25519 library ----
static inline void nxClamp(uint8_t k[32]) { k[0] &= 248; k[31] &= 127; k[31] |= 64; }

// pub = X25519(priv, 9). `priv` is clamped in place.
static inline bool nxX25519Public(uint8_t priv[32], uint8_t pub[32], NxRng rng, void *rctx) {
  nxClamp(priv);
  mbedtls_ecp_group g; mbedtls_mpi d; mbedtls_ecp_point q;
  mbedtls_ecp_group_init(&g); mbedtls_mpi_init(&d); mbedtls_ecp_point_init(&q);
  size_t olen = 0;
  bool ok = mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
            mbedtls_mpi_read_binary_le(&d, priv, 32) == 0 &&
            mbedtls_ecp_mul(&g, &q, &d, &g.G, rng, rctx) == 0 &&
            mbedtls_ecp_point_write_binary(&g, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, pub, 32) == 0 && olen == 32;
  mbedtls_ecp_group_free(&g); mbedtls_mpi_free(&d); mbedtls_ecp_point_free(&q);
  return ok;
}

// New key pair from the random source.
static inline bool nxX25519Keygen(uint8_t priv[32], uint8_t pub[32], NxRng rng, void *rctx) {
  if (rng(rctx, priv, 32) != 0) return false;
  return nxX25519Public(priv, pub, rng, rctx);
}

// shared = X25519(priv, peerPub). Fails on an all-zero result (bad peer key).
static inline bool nxX25519Shared(const uint8_t priv[32], const uint8_t peerPub[32], uint8_t out[32], NxRng rng, void *rctx) {
  uint8_t k[32]; memcpy(k, priv, 32); nxClamp(k);
  uint8_t u[32]; memcpy(u, peerPub, 32); u[31] &= 127;   // RFC 7748: ignore the top bit
  mbedtls_ecp_group g; mbedtls_mpi d, z; mbedtls_ecp_point p;
  mbedtls_ecp_group_init(&g); mbedtls_mpi_init(&d); mbedtls_mpi_init(&z); mbedtls_ecp_point_init(&p);
  bool ok = mbedtls_ecp_group_load(&g, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
            mbedtls_mpi_read_binary_le(&d, k, 32) == 0 &&
            mbedtls_ecp_point_read_binary(&g, &p, u, 32) == 0 &&
            mbedtls_ecdh_compute_shared(&g, &z, &p, &d, rng, rctx) == 0 &&
            mbedtls_mpi_write_binary_le(&z, out, 32) == 0;
  mbedtls_ecp_group_free(&g); mbedtls_mpi_free(&d); mbedtls_mpi_free(&z); mbedtls_ecp_point_free(&p);
  memset(k, 0, sizeof(k));
  if (!ok) return false;
  uint8_t acc = 0;
  for (int i = 0; i < 32; i++) acc |= out[i];
  return acc != 0;
}

static inline void nxDeriveLmk(const uint8_t shared[32], const uint8_t dockMac[6], const uint8_t boxMac[6], uint8_t lmk[16]) {
  uint8_t h[32];
  nxSha256Parts("nexify-lmk", shared, 32, dockMac, 6, boxMac, 6, h);
  memcpy(lmk, h, 16);
}

static inline uint16_t nxCheckCode(const uint8_t shared[32]) {
  uint8_t h[32];
  nxSha256Parts("nexify-check", shared, 32, nullptr, 0, nullptr, 0, h);
  uint32_t v = ((uint32_t)h[0] << 24) | ((uint32_t)h[1] << 16) | ((uint32_t)h[2] << 8) | h[3];
  return (uint16_t)(v % 10000u);
}

static inline void nxTag(const uint8_t lmk[16], const void *data, size_t len, uint8_t tag[8]) {
  uint8_t mac[32];
  nxHmac(lmk, 16, (const uint8_t *)data, len, nullptr, 0, nullptr, 0, mac);
  memcpy(tag, mac, 8);
}

static inline bool nxTagOk(const uint8_t lmk[16], const void *data, size_t len, const uint8_t tag[8]) {
  uint8_t t[8];
  nxTag(lmk, data, len, t);
  uint8_t d = 0;
  for (int i = 0; i < 8; i++) d |= t[i] ^ tag[i];
  return d == 0;
}
