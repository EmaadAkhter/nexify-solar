//! People and permissions: password hashing, session tokens, invite codes and
//! the four roles an org member can have.

use argon2::Argon2;
use argon2::password_hash::{PasswordHash, PasswordHasher, PasswordVerifier, SaltString};
use rand::Rng;
use serde::{Deserialize, Serialize};

/// What a member of an org may do. Each role can do everything the ones
/// below it can.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Role {
    /// Sees the org's sites, devices and cases.
    Viewer,
    /// Also sends clean/stop commands, acknowledges cases, writes notes.
    Operator,
    /// Also adds and removes devices, edits sites, invites people.
    Admin,
    /// Also manages other admins and owners, and renames the org.
    Owner,
}

impl Role {
    pub fn parse(s: &str) -> Option<Role> {
        Some(match s {
            "viewer" => Role::Viewer,
            "operator" => Role::Operator,
            "admin" => Role::Admin,
            "owner" => Role::Owner,
            _ => return None,
        })
    }
    pub fn as_str(self) -> &'static str {
        match self {
            Role::Viewer => "viewer",
            Role::Operator => "operator",
            Role::Admin => "admin",
            Role::Owner => "owner",
        }
    }
}

pub const MIN_PASSWORD: usize = 10;
pub const MAX_PASSWORD: usize = 200;

/// argon2id with the crate's defaults (19 MiB, 2 passes): ~30–80 ms on a
/// small shared CPU. Call it from a blocking thread.
pub fn hash_password(pw: &str) -> String {
    let mut salt = [0u8; 16];
    rand::rng().fill(&mut salt);
    let salt = SaltString::encode_b64(&salt).expect("16 bytes is a valid salt");
    Argon2::default()
        .hash_password(pw.as_bytes(), &salt)
        .expect("argon2 with default params")
        .to_string()
}

pub fn verify_password(hash: &str, pw: &str) -> bool {
    PasswordHash::new(hash)
        .map(|h| Argon2::default().verify_password(pw.as_bytes(), &h).is_ok())
        .unwrap_or(false)
}

/// A hash to check against when the email is unknown, so a failed sign-in
/// takes the same time whether or not the account exists.
pub fn dummy_hash() -> &'static str {
    static H: std::sync::OnceLock<String> = std::sync::OnceLock::new();
    H.get_or_init(|| hash_password("nexify-no-such-user"))
}

/// Lower-case and trim; None unless it looks like `a@b.c`.
pub fn normalise_email(s: &str) -> Option<String> {
    let e = s.trim().to_lowercase();
    let (local, domain) = e.split_once('@')?;
    let ok = !local.is_empty()
        && e.len() <= 200
        && domain.contains('.')
        && !domain.starts_with('.')
        && !domain.ends_with('.')
        && !e.chars().any(|c| c.is_whitespace() || c == '<' || c == '>');
    ok.then_some(e)
}

/// Session tokens start with `nxs_`, so the API can tell them from org API tokens.
pub const SESSION_PREFIX: &str = "nxs_";

pub fn new_session_token() -> String {
    format!("{SESSION_PREFIX}{}", random_hex(24))
}

/// Invite codes go in a link: 20 hex characters (80 bits).
pub fn new_invite_code() -> String {
    random_hex(10)
}

pub fn valid_invite_code(s: &str) -> bool {
    s.len() == 20 && s.bytes().all(|b| b.is_ascii_hexdigit())
}

fn random_hex(n: usize) -> String {
    let mut b = vec![0u8; n];
    rand::rng().fill(&mut b[..]);
    hex::encode(b)
}

/// An org id from its name: `sunrise-solar-3f9a1c`.
pub fn org_id_for(name: &str) -> String {
    let slug: String = name
        .to_lowercase()
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() { c } else { '-' })
        .collect::<String>()
        .split('-')
        .filter(|s| !s.is_empty())
        .collect::<Vec<_>>()
        .join("-");
    let slug = &slug[..slug.len().min(32)];
    let slug = slug.trim_end_matches('-');
    if slug.is_empty() {
        format!("org-{}", random_hex(3))
    } else {
        format!("{slug}-{}", random_hex(3))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn passwords() {
        let h = hash_password("correct horse battery");
        assert!(h.starts_with("$argon2id$"));
        assert!(verify_password(&h, "correct horse battery"));
        assert!(!verify_password(&h, "wrong"));
        assert!(!verify_password("not a hash", "x"));
        assert!(!verify_password(dummy_hash(), "x"));
    }

    #[test]
    fn roles_order() {
        assert!(
            Role::Owner > Role::Admin
                && Role::Admin > Role::Operator
                && Role::Operator > Role::Viewer
        );
        for r in [Role::Viewer, Role::Operator, Role::Admin, Role::Owner] {
            assert_eq!(Role::parse(r.as_str()), Some(r));
        }
        assert_eq!(Role::parse("root"), None);
    }

    #[test]
    fn emails() {
        assert_eq!(
            normalise_email(" Vaiz@Example.COM ").as_deref(),
            Some("vaiz@example.com")
        );
        assert_eq!(normalise_email("nope"), None);
        assert_eq!(normalise_email("a@b"), None);
        assert_eq!(normalise_email("a b@c.d"), None);
    }

    #[test]
    fn ids_and_codes() {
        let id = org_id_for("Sunrise Solar & Co.");
        assert!(id.starts_with("sunrise-solar-co-"), "{id}");
        assert!(crate::auth::valid_device_id(&id));
        assert!(org_id_for("!!!").starts_with("org-"));
        assert!(valid_invite_code(&new_invite_code()));
        assert!(new_session_token().starts_with(SESSION_PREFIX));
    }
}
