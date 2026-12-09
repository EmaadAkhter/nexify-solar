// Host test for nexify_crypto.h:
//   g++ -std=c++17 -I.. test_crypto.cpp -lmbedcrypto -o t && ./t
#include "nexify_crypto.h"
#include <cstdlib>
#include <cstdio>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void unhex(const char *s, uint8_t *o) { for (int i = 0; s[2 * i]; i++) sscanf(s + 2 * i, "%2hhx", &o[i]); }
static int rng(void *, unsigned char *o, size_t n) { for (size_t i = 0; i < n; i++) o[i] = rand() & 255; return 0; }

int main() {
  // Same vector as backend/crates/domain/src/auth.rs::known_vector
  char sig[65];
  CHECK(nxSignUpload("0123456789abcdef0123456789abcdef", 1765260000, "{}", 2, sig));
  CHECK(strcmp(sig, "f1f2f9ebfab378a0a6d254f9d344f26eb2f164a07e7e1e9d42371f50fc71051c") == 0);

  // RFC 7748 §6.1
  uint8_t a[32], b[32], ap[32], bp[32], s1[32], s2[32], want[32], wantAp[32];
  unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a);
  unhex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b);
  unhex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", wantAp);
  unhex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", want);
  CHECK(nxX25519Public(a, ap, rng, nullptr));
  CHECK(memcmp(ap, wantAp, 32) == 0);
  CHECK(nxX25519Public(b, bp, rng, nullptr));
  CHECK(nxX25519Shared(a, bp, s1, rng, nullptr));
  CHECK(nxX25519Shared(b, ap, s2, rng, nullptr));
  CHECK(memcmp(s1, want, 32) == 0);
  CHECK(memcmp(s2, want, 32) == 0);

  // Fresh pairs agree; LMK and check code are the same on both sides.
  uint8_t dp[32], dP[32], bx[32], bX[32], k1[32], k2[32];
  CHECK(nxX25519Keygen(dp, dP, rng, nullptr));
  CHECK(nxX25519Keygen(bx, bX, rng, nullptr));
  CHECK(nxX25519Shared(dp, bX, k1, rng, nullptr));
  CHECK(nxX25519Shared(bx, dP, k2, rng, nullptr));
  CHECK(memcmp(k1, k2, 32) == 0);
  const uint8_t dm[6] = {1, 2, 3, 4, 5, 6}, bm[6] = {9, 8, 7, 6, 5, 4};
  uint8_t l1[16], l2[16];
  nxDeriveLmk(k1, dm, bm, l1);
  nxDeriveLmk(k2, dm, bm, l2);
  CHECK(memcmp(l1, l2, 16) == 0);
  CHECK(nxCheckCode(k1) == nxCheckCode(k2));
  CHECK(nxCheckCode(k1) < 10000);

  // An all-zero (low-order) peer key is refused.
  uint8_t zero[32] = {0};
  CHECK(!nxX25519Shared(dp, zero, k1, rng, nullptr));

  // Tags
  uint8_t pkt[20] = {1, 2, 3}, tag[8];
  nxTag(l1, pkt, sizeof(pkt), tag);
  CHECK(nxTagOk(l1, pkt, sizeof(pkt), tag));
  pkt[0] ^= 1;
  CHECK(!nxTagOk(l1, pkt, sizeof(pkt), tag));

  printf(fails ? "%d FAILED\n" : "all crypto tests passed\n", fails);
  return fails ? 1 : 0;
}
