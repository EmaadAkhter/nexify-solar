use serde::{Deserialize, Serialize};

/// Verdict names exactly as `nxVerdictName()` prints them in the firmware.
/// Unknown names read as `Starting`, so a newer firmware never breaks ingest.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub enum Verdict {
    #[default]
    Starting,
    Healthy,
    LowLight,
    Cloud,
    Dust,
    Shade,
    Wiring,
    RefFault,
    Uncertain,
    Watching,
}

impl Verdict {
    pub fn as_str(self) -> &'static str {
        match self {
            Verdict::Starting => "starting",
            Verdict::Healthy => "healthy",
            Verdict::LowLight => "low_light",
            Verdict::Cloud => "cloud",
            Verdict::Dust => "dust",
            Verdict::Shade => "shade",
            Verdict::Wiring => "wiring",
            Verdict::RefFault => "ref_fault",
            Verdict::Uncertain => "uncertain",
            Verdict::Watching => "watching",
        }
    }
    pub fn parse(s: &str) -> Verdict {
        match s {
            "healthy" => Verdict::Healthy,
            "low_light" => Verdict::LowLight,
            "cloud" => Verdict::Cloud,
            "dust" => Verdict::Dust,
            "shade" => Verdict::Shade,
            "wiring" => Verdict::Wiring,
            "ref_fault" => Verdict::RefFault,
            "uncertain" => Verdict::Uncertain,
            "watching" => Verdict::Watching,
            _ => Verdict::Starting,
        }
    }
    /// Causes the console treats as a fault (money lost that could be won back).
    pub fn is_fault(self) -> bool {
        matches!(self, Verdict::Dust | Verdict::Shade | Verdict::Wiring)
    }
}

impl Serialize for Verdict {
    fn serialize<S: serde::Serializer>(&self, s: S) -> Result<S::Ok, S::Error> {
        s.serialize_str(self.as_str())
    }
}

impl<'de> Deserialize<'de> for Verdict {
    fn deserialize<D: serde::Deserializer<'de>>(d: D) -> Result<Self, D::Error> {
        let s = Option::<String>::deserialize(d)?;
        Ok(s.as_deref().map(Verdict::parse).unwrap_or_default())
    }
}

/// One 10-second sample from the dock (`{"k":"r",...}`). Short keys match the
/// firmware JSON so the same struct reads the upload and writes the table.
/// Every number is optional: the firmware prints `null` for NaN.
#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
pub struct Reading {
    pub t: i64,
    pub v: Option<f32>,
    pub i: Option<f32>,
    pub p: Option<f32>,
    pub pe: Option<f32>,
    pub pr: Option<f32>,
    pub lo: Option<f32>,
    pub gc: Option<f32>,
    pub gt: Option<f32>,
    pub gs: Option<f32>,
    pub gcs: Option<f32>,
    pub el: Option<f32>,
    pub sr: Option<f32>,
    pub di: Option<f32>,
    pub tp: Option<f32>,
    pub ta: Option<f32>,
    #[serde(default)]
    pub vd: Verdict,
    pub cf: Option<i32>,
    pub ac: Option<String>,
    pub rb: Option<String>,
    pub ly: Option<i32>,
}

/// One I–V sweep (`{"k":"s",...}`), already downsampled on the dock.
#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
pub struct Sweep {
    pub t: i64,
    pub g: Option<f32>,
    pub tc: Option<f32>,
    pub voc: Option<f32>,
    pub isc: Option<f32>,
    pub pmax: Option<f32>,
    pub vmp: Option<f32>,
    pub imp: Option<f32>,
    pub ff: Option<f32>,
    pub rs: Option<f32>,
    pub humps: Option<i32>,
    pub pexp: Option<f32>,
    pub ms: Option<i32>,
    #[serde(default)]
    pub v: Vec<f32>,
    #[serde(default)]
    pub i: Vec<f32>,
}

/// Something that happened on the dock (`{"k":"e",...}`): boot, verdict
/// change, clean start/done, recovery, robot fault, sensor inventory.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct DeviceEvent {
    pub t: i64,
    #[serde(rename = "type")]
    pub kind: String,
    #[serde(default)]
    pub data: serde_json::Value,
}

/// One line of an upload batch, tagged by `k`.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "k")]
pub enum Item {
    #[serde(rename = "r")]
    Reading(Reading),
    #[serde(rename = "s")]
    Sweep(Sweep),
    #[serde(rename = "e")]
    Event(DeviceEvent),
}

impl Item {
    pub fn t(&self) -> i64 {
        match self {
            Item::Reading(r) => r.t,
            Item::Sweep(s) => s.t,
            Item::Event(e) => e.t,
        }
    }
}

/// The body the dock POSTs: `{"device","fw","items":[...]}`. Items stay raw
/// so one malformed line is dropped instead of failing the whole batch.
#[derive(Debug, Clone, Deserialize)]
pub struct UploadBatch {
    #[serde(default)]
    pub device: Option<String>,
    #[serde(default)]
    pub fw: Option<String>,
    #[serde(default)]
    pub items: Vec<serde_json::Value>,
}

/// Earliest timestamp we accept: 2024-01-01. Anything older means the dock's
/// clock was not set yet.
pub const MIN_VALID_TS: i64 = 1_704_067_200;

impl UploadBatch {
    /// Parse the items, dropping malformed lines and unset clocks.
    /// Returns (items, dropped).
    pub fn parse_items(&self, max: usize) -> (Vec<Item>, usize) {
        let mut out = Vec::with_capacity(self.items.len().min(max));
        let mut dropped = 0;
        for raw in self.items.iter().take(max) {
            match serde_json::from_value::<Item>(raw.clone()) {
                Ok(it) if it.t() >= MIN_VALID_TS => out.push(it),
                _ => dropped += 1,
            }
        }
        dropped += self.items.len().saturating_sub(max);
        (out, dropped)
    }
}

/// What goes on the bus for every accepted item: the item plus who sent it.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Telemetry {
    pub device_id: String,
    pub fw: Option<String>,
    /// Server receive time, unix seconds.
    pub rx: i64,
    pub item: Item,
}

/// Device kinds that can be registered.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum DeviceKind {
    Dock,
    Box,
    Node,
}

impl DeviceKind {
    pub fn as_str(self) -> &'static str {
        match self {
            DeviceKind::Dock => "dock",
            DeviceKind::Box => "box",
            DeviceKind::Node => "node",
        }
    }
}

/// Domain events the server itself raises (on `nexify.event.*`), consumed by
/// the cases worker and the live SSE feed.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
pub enum ServerEvent {
    DeviceClaimed {
        device_id: String,
        org_id: String,
        site_id: String,
        at: i64,
    },
    StateUpdated {
        device_id: String,
        site_id: Option<String>,
        at: i64,
    },
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_firmware_reading_line() {
        let line = r#"{"k":"r","t":1765260000,"v":17.512,"i":0.8123,"p":14.226,"pe":15.1,"pr":0.942,"lo":5.8,
            "gc":812,"gt":790,"gs":null,"gcs":905,"el":42.1,"sr":0.973,"di":4.2,"tp":41.5,"ta":31.0,
            "vd":"dust","cf":82,"ac":"clean_scheduled","rb":"docked","ly":3}"#;
        let it: Item = serde_json::from_str(line).unwrap();
        let Item::Reading(r) = it else {
            panic!("not a reading")
        };
        assert_eq!(r.vd, Verdict::Dust);
        assert_eq!(r.gs, None);
        assert_eq!(r.cf, Some(82));
    }

    #[test]
    fn unknown_verdict_is_starting() {
        assert_eq!(Verdict::parse("banana"), Verdict::Starting);
        assert_eq!(Verdict::parse("ref_fault"), Verdict::RefFault);
    }

    #[test]
    fn batch_drops_bad_lines() {
        let b: UploadBatch = serde_json::from_str(
            r#"{"device":"dock-01","fw":"1.0.0","items":[
                {"k":"e","t":1765260000,"type":"boot","data":{}},
                {"k":"r","t":12,"p":1},
                {"k":"x","t":1765260000},
                {"k":"s","t":1765260010,"voc":21.5,"v":[0,1],"i":[1,0]}
            ]}"#,
        )
        .unwrap();
        let (items, dropped) = b.parse_items(500);
        assert_eq!(items.len(), 2);
        assert_eq!(dropped, 2);
    }
}
