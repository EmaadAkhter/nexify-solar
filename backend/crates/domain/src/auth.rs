//! Device identity and request signing.
//!
//! * Each device has a key derived from the server's master key, so the
//!   database never stores a usable secret:
//!   `key = hex(HMAC-SHA256(master, "nexify-device:{id}:{ver}")[..16])`.
//!   The 32-character key is written to the dock once, at provisioning.
//! * Every upload carries `x-device-id`, `x-ts` (unix seconds) and
//!   `x-sig = hex(HMAC-SHA256(key, "{ts}.{body}"))`. The server accepts a
//!   clock skew of five minutes; inserts are idempotent so a replay inside
//!   that window changes nothing.
//! * v1 firmware sent the key itself in `x-device-key`. That still works
//!   (constant-time compare) until every dock is reflashed.

use hmac::{Hmac, Mac};
use rand::Rng;
use sha2::{Digest, Sha256};

type HmacSha256 = Hmac<Sha256>;

pub const MAX_SKEW_S: i64 = 300;

/// Device ids are used as NATS subject tokens and partition keys:
/// 3–48 characters of `[A-Za-z0-9_-]`.
pub fn valid_device_id(id: &str) -> bool {
    (3..=48).contains(&id.len())
        && id
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_')
}

pub fn derive_device_key(master: &[u8], device_id: &str, key_ver: i32) -> String {
    let mut mac = HmacSha256::new_from_slice(master).expect("hmac accepts any key length");
    mac.update(format!("nexify-device:{device_id}:{key_ver}").as_bytes());
    hex::encode(&mac.finalize().into_bytes()[..16])
}

pub fn sign(key: &str, ts: i64, body: &[u8]) -> String {
    let mut mac = HmacSha256::new_from_slice(key.as_bytes()).expect("hmac accepts any key length");
    mac.update(ts.to_string().as_bytes());
    mac.update(b".");
    mac.update(body);
    hex::encode(mac.finalize().into_bytes())
}

#[derive(Debug, PartialEq, Eq, thiserror::Error)]
pub enum AuthError {
    #[error("missing signature headers")]
    Missing,
    #[error("timestamp outside the allowed window")]
    Skew,
    #[error("bad signature")]
    BadSignature,
}

/// Check `x-sig` for a body. `now` is passed in so tests are deterministic.
pub fn verify(key: &str, ts: i64, body: &[u8], sig_hex: &str, now: i64) -> Result<(), AuthError> {
    if (now - ts).abs() > MAX_SKEW_S {
        return Err(AuthError::Skew);
    }
    let sig = hex::decode(sig_hex).map_err(|_| AuthError::BadSignature)?;
    let mut mac = HmacSha256::new_from_slice(key.as_bytes()).expect("hmac accepts any key length");
    mac.update(ts.to_string().as_bytes());
    mac.update(b".");
    mac.update(body);
    mac.verify_slice(&sig).map_err(|_| AuthError::BadSignature)
}

/// Constant-time compare for the legacy `x-device-key` header.
pub fn legacy_key_ok(expected: &str, given: &str) -> bool {
    let a = Sha256::digest(expected.as_bytes());
    let b = Sha256::digest(given.as_bytes());
    a.iter()
        .zip(b.iter())
        .fold(0u8, |acc, (x, y)| acc | (x ^ y))
        == 0
}

pub fn sha256_hex(s: &str) -> String {
    hex::encode(Sha256::digest(s.as_bytes()))
}

/// Crockford base32 without I, L, O, U: easy to read off a small screen.
const CLAIM_ALPHABET: &[u8] = b"0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/// A claim code shown on the control box, e.g. `7KQ4-M2XD` (40 bits).
pub fn new_claim_code() -> String {
    let mut rng = rand::rng();
    let chars: String = (0..8)
        .map(|_| CLAIM_ALPHABET[rng.random_range(0..CLAIM_ALPHABET.len())] as char)
        .collect();
    format!("{}-{}", &chars[..4], &chars[4..])
}

/// Normalise what a person typed: upper-case, drop spaces and dashes, map
/// look-alikes (O→0, I/L→1), then re-insert the dash.
pub fn normalise_claim_code(input: &str) -> Option<String> {
    let s: String = input
        .chars()
        .filter(|c| !c.is_whitespace() && *c != '-')
        .map(|c| match c.to_ascii_uppercase() {
            'O' => '0',
            'I' | 'L' => '1',
            c => c,
        })
        .collect();
    if s.len() != 8 || !s.bytes().all(|b| CLAIM_ALPHABET.contains(&b)) {
        return None;
    }
    Some(format!("{}-{}", &s[..4], &s[4..]))
}

/// Random console/API token.
pub fn new_token() -> String {
    let mut b = [0u8; 24];
    rand::rng().fill(&mut b);
    hex::encode(b)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn derive_is_stable_and_distinct() {
        let a = derive_device_key(b"master", "dock-a1b2c3", 1);
        assert_eq!(a.len(), 32);
        assert_eq!(a, derive_device_key(b"master", "dock-a1b2c3", 1));
        assert_ne!(a, derive_device_key(b"master", "dock-a1b2c3", 2));
        assert_ne!(a, derive_device_key(b"other", "dock-a1b2c3", 1));
    }

    #[test]
    fn sign_verify_roundtrip() {
        let key = derive_device_key(b"m", "dock-01", 1);
        let body = br#"{"items":[]}"#;
        let sig = sign(&key, 1000, body);
        assert_eq!(verify(&key, 1000, body, &sig, 1100), Ok(()));
        assert_eq!(
            verify(&key, 1000, b"tampered", &sig, 1100),
            Err(AuthError::BadSignature)
        );
        assert_eq!(verify(&key, 1000, body, &sig, 2000), Err(AuthError::Skew));
        assert_eq!(
            verify(&key, 1000, body, "zz", 1000),
            Err(AuthError::BadSignature)
        );
    }

    #[test]
    fn known_vector() {
        // Same vector is checked in the firmware host test, so both sides agree.
        assert_eq!(
            sign("0123456789abcdef0123456789abcdef", 1765260000, b"{}"),
            "f1f2f9ebfab378a0a6d254f9d344f26eb2f164a07e7e1e9d42371f50fc71051c"
        );
    }

    #[test]
    fn claim_codes() {
        let c = new_claim_code();
        assert_eq!(c.len(), 9);
        assert_eq!(normalise_claim_code(&c.to_lowercase()), Some(c.clone()));
        assert_eq!(
            normalise_claim_code("7kq4 m2xd").as_deref(),
            Some("7KQ4-M2XD")
        );
        assert_eq!(
            normalise_claim_code("OIL0-0000").as_deref(),
            Some("0110-0000")
        );
        assert_eq!(normalise_claim_code("short"), None);
        assert_eq!(normalise_claim_code("UUUU-UUUU"), None);
    }

    #[test]
    fn device_ids() {
        assert!(valid_device_id("dock-a1b2c3d4e5f6"));
        assert!(!valid_device_id("dock.01"));
        assert!(!valid_device_id("a>"));
    }
}
