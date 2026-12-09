//! Over-the-air firmware updates: the rules both the API and the tests use.
//!
//! A release is an ESP32 app image (`firmware.bin` from `pio run`). The API
//! stores it in 64 KiB chunks; a rollout points one device at a version; the
//! dock learns about it from its upload reply, downloads it with a signed
//! GET, checks the SHA-256, writes it to the other OTA slot and reboots. If
//! the new build can't reach the cloud within a few boots it switches back
//! by itself and reports `rolled_back`.

use sha2::{Digest, Sha256};

/// Only the dock has Wi-Fi; the control box is updated over USB.
pub const KINDS: [&str; 1] = ["dock"];
pub const CHUNK: usize = 64 * 1024;
/// The OTA slot size in firmware/dock/partitions_ota.csv (0x1A0000).
pub const MAX_IMAGE: usize = 0x1A_0000;
/// ESP32 app images start with this byte (esp_image_header_t.magic).
pub const IMAGE_MAGIC: u8 = 0xE9;
/// Statuses a rollout can be in. The first three are still "in flight".
pub const ACTIVE: [&str; 3] = ["pending", "downloading", "installed"];
pub const STATUSES: [&str; 7] = [
    "pending",
    "downloading",
    "installed",
    "done",
    "failed",
    "rolled_back",
    "cancelled",
];
/// After this many failed attempts a rollout stops being offered.
pub const MAX_ATTEMPTS: i32 = 3;

/// `1.2.3`, optionally with a `-suffix` (letters, digits, dots, dashes).
pub fn valid_version(v: &str) -> bool {
    if v.is_empty() || v.len() > 32 {
        return false;
    }
    let (core, suffix) = match v.split_once('-') {
        Some((c, s)) => (c, Some(s)),
        None => (v, None),
    };
    let parts: Vec<&str> = core.split('.').collect();
    let core_ok = parts.len() == 3
        && parts
            .iter()
            .all(|p| !p.is_empty() && p.len() <= 5 && p.bytes().all(|b| b.is_ascii_digit()));
    let suffix_ok = suffix.is_none_or(|s| {
        !s.is_empty()
            && s.bytes()
                .all(|b| b.is_ascii_alphanumeric() || b == b'.' || b == b'-')
    });
    core_ok && suffix_ok
}

/// Check an uploaded image before we store it.
pub fn check_image(bytes: &[u8]) -> Result<(), String> {
    if bytes.len() < 256 {
        return Err("The file is too small to be an ESP32 firmware image.".into());
    }
    if bytes.len() > MAX_IMAGE {
        return Err(format!(
            "The image is {} bytes; the OTA slot holds {MAX_IMAGE}.",
            bytes.len()
        ));
    }
    if bytes[0] != IMAGE_MAGIC {
        return Err("Not an ESP32 app image (use .pio/build/dock/firmware.bin, not the merged or bootloader file).".into());
    }
    Ok(())
}

pub fn sha256_hex(bytes: &[u8]) -> String {
    hex::encode(Sha256::digest(bytes))
}

/// Compare dotted versions numerically (`0.10.0` > `0.9.3`); a suffix sorts
/// before the plain release (`1.0.0-rc1` < `1.0.0`).
pub fn cmp_versions(a: &str, b: &str) -> std::cmp::Ordering {
    fn split(v: &str) -> (Vec<u64>, Option<&str>) {
        let (core, suf) = match v.split_once('-') {
            Some((c, s)) => (c, Some(s)),
            None => (v, None),
        };
        (
            core.split('.').map(|p| p.parse().unwrap_or(0)).collect(),
            suf,
        )
    }
    let (ca, sa) = split(a);
    let (cb, sb) = split(b);
    ca.cmp(&cb).then_with(|| match (sa, sb) {
        (None, None) => std::cmp::Ordering::Equal,
        (None, Some(_)) => std::cmp::Ordering::Greater,
        (Some(_), None) => std::cmp::Ordering::Less,
        (Some(x), Some(y)) => x.cmp(y),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::cmp::Ordering::*;

    #[test]
    fn versions() {
        for ok in ["0.2.0", "1.10.3", "0.3.0-rc1", "2.0.0-beta.2"] {
            assert!(valid_version(ok), "{ok}");
        }
        for bad in [
            "",
            "1.2",
            "1.2.3.4",
            "v1.2.3",
            "1.2.x",
            "1.2.3-",
            "1.2.3-a b",
            "1.2.3/../x",
        ] {
            assert!(!valid_version(bad), "{bad}");
        }
        assert_eq!(cmp_versions("0.10.0", "0.9.9"), Greater);
        assert_eq!(cmp_versions("1.0.0-rc1", "1.0.0"), Less);
        assert_eq!(cmp_versions("0.3.0", "0.3.0"), Equal);
    }

    #[test]
    fn images() {
        let mut img = vec![0u8; 1024];
        assert!(check_image(&img).is_err());
        img[0] = IMAGE_MAGIC;
        assert!(check_image(&img).is_ok());
        assert!(check_image(&img[..100]).is_err());
        let big = vec![IMAGE_MAGIC; MAX_IMAGE + 1];
        assert!(check_image(&big).is_err());
        assert_eq!(sha256_hex(b"abc").len(), 64);
    }
}
