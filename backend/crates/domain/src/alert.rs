//! Alerts: which case events need a person, and what the message says.
//!
//! The dock and robot take care of dust on their own, so dust never alerts.
//! A person is needed for wiring, new shade, a faulty reference cell, a
//! stopped robot, and a clean that did not bring the output back.

use serde::{Deserialize, Serialize};

/// Raised by the cases worker on `nexify.alert.<device>`.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Alert {
    /// Stable id (the case id plus what happened), so a replay is one alert.
    pub id: String,
    pub device_id: String,
    pub site_id: String,
    pub case_id: String,
    /// wiring | shade | ref_fault | robot | revised | test
    pub reason: String,
    pub title: String,
    pub detail: String,
    /// Unix seconds of the event that raised it.
    pub t: i64,
}

/// Case causes that need someone on site.
pub fn needs_person(cause: &str) -> bool {
    matches!(cause, "wiring" | "shade" | "ref_fault" | "uncertain")
}

/// Events older than this are history being replayed (a backfill, a
/// restarted worker), not news: no alert.
pub const FRESH_S: i64 = 2 * 3600;

pub fn what_to_do(reason: &str) -> &'static str {
    match reason {
        "wiring" => "Send a technician to check the connectors and cables.",
        "shade" => "Look for something new shading the panels.",
        "ref_fault" => "Clean or check the reference cells on the dock.",
        "robot" => "Check the robot and its rail, then clear the fault.",
        "revised" => "Cleaning did not help: the loss has another cause. Have someone look.",
        "test" => "This is a test. Nothing to do.",
        _ => "Have a look.",
    }
}

/// Short text for SMS and WhatsApp (one segment where possible).
pub fn short_text(site: &str, a: &Alert, link: &str) -> String {
    let mut t = if a.reason == "test" {
        format!("Nexify test alert for {site}. Alerts reach this number. Nothing to do.")
    } else {
        format!(
            "Nexify: {site} needs a person. {}. {}",
            a.title,
            what_to_do(&a.reason)
        )
    };
    if !link.is_empty() {
        t.push(' ');
        t.push_str(link);
    }
    t
}

/// Email subject and plain-text body.
pub fn email(site: &str, a: &Alert, link: &str) -> (String, String) {
    if a.reason == "test" {
        return (
            format!("Nexify test alert for {site}"),
            format!(
                "This is a test of Nexify alerts for {site}.\n\n{}\n\nWhen a site needs a person (wiring, new shade, a stopped robot, a clean that did not help) you will get a message like this one.\n",
                a.detail
            ),
        );
    }
    let subject = format!("{site}: {}", a.title);
    let mut body = format!(
        "{site} needs a person.\n\n{}.\n{}\n\nWhat to do: {}\n",
        a.title,
        if a.detail.is_empty() { "" } else { &a.detail },
        what_to_do(&a.reason)
    );
    if !link.is_empty() {
        body.push_str(&format!("\nOpen the site: {link}\n"));
    }
    body.push_str("\nYou get this because alerts are on for your organisation in the Nexify console (Alerts).\n");
    (subject, body)
}

/// A plausible email address (the provider does the real check).
pub fn valid_email(e: &str) -> bool {
    let e = e.trim();
    e.len() <= 120
        && !e.contains(char::is_whitespace)
        && e.split_once('@').is_some_and(|(u, d)| {
            !u.is_empty() && d.contains('.') && !d.starts_with('.') && !d.ends_with('.')
        })
}

/// An E.164 phone number: + then 8 to 15 digits.
pub fn valid_phone(p: &str) -> bool {
    let p = p.trim();
    p.strip_prefix('+').is_some_and(|d| {
        (8..=15).contains(&d.len()) && d.bytes().all(|b| b.is_ascii_digit()) && !d.starts_with('0')
    })
}

/// Split a comma or newline separated list, trimmed, without blanks or repeats.
pub fn split_list(s: &str) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    for x in s.split([',', '\n', ';']) {
        let x = x.trim().to_owned();
        if !x.is_empty() && !out.iter().any(|o| o.eq_ignore_ascii_case(&x)) {
            out.push(x);
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rules() {
        assert!(needs_person("wiring") && needs_person("shade") && !needs_person("dust"));
        assert!(
            valid_email("ops@example.in")
                && !valid_email("ops@example")
                && !valid_email("a b@x.in")
        );
        assert!(
            valid_phone("+919876543210") && !valid_phone("9876543210") && !valid_phone("+91 98765")
        );
        assert_eq!(
            split_list("a@x.in, b@x.in,\nA@x.in;"),
            vec!["a@x.in", "b@x.in"]
        );
        let a = Alert {
            id: "x".into(),
            device_id: "dock-1".into(),
            site_id: "s".into(),
            case_id: "c".into(),
            reason: "wiring".into(),
            title: "Wiring detected".into(),
            detail: "Rs up 3 ohm".into(),
            t: 0,
        };
        let s = short_text("Kothari house", &a, "https://x/console/s");
        assert!(
            s.starts_with("Nexify: Kothari house needs a person. Wiring detected.")
                && s.ends_with("/console/s")
        );
        let (subj, body) = email("Kothari house", &a, "");
        assert_eq!(subj, "Kothari house: Wiring detected");
        assert!(body.contains("technician"));
    }
}
