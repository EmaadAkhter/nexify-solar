//! NATS subject names. Device ids are restricted to `[A-Za-z0-9_-]` (see
//! `auth::valid_device_id`) so they are always a single subject token.

/// JetStream stream that holds everything devices send.
pub const STREAM_TELEMETRY: &str = "TELEMETRY";
pub const TELEMETRY_ALL: &str = "telemetry.>";
/// JetStream stream for events the server raises itself.
pub const STREAM_SERVER: &str = "NEXIFY";
pub const SERVER_ALL: &str = "nexify.>";

pub fn reading(device: &str) -> String {
    format!("telemetry.reading.{device}")
}
pub fn sweep(device: &str) -> String {
    format!("telemetry.sweep.{device}")
}
pub fn event(device: &str) -> String {
    format!("telemetry.event.{device}")
}
pub fn server_event(kind: &str, device: &str) -> String {
    format!("nexify.{kind}.{device}")
}

/// Subject for an item, chosen by its kind.
pub fn for_item(item: &crate::Item, device: &str) -> String {
    match item {
        crate::Item::Reading(_) => reading(device),
        crate::Item::Sweep(_) => sweep(device),
        crate::Item::Event(_) => event(device),
    }
}

/// Live UI notifications on core NATS (not stored in any stream).
pub fn live_state(device: &str) -> String {
    format!("live.state.{device}")
}
pub const LIVE_ALL: &str = "live.>";
