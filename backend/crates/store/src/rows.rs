//! Row structs, one per table shape. Column names match the CQL schema.

use chrono::{DateTime, NaiveDate, Utc};
use scylla::{DeserializeRow, SerializeRow};
use serde::Serialize;

pub fn ts(t: i64) -> DateTime<Utc> {
    DateTime::from_timestamp(t, 0).unwrap_or_default()
}

#[derive(Debug, Clone, SerializeRow, DeserializeRow)]
pub struct ReadingRow {
    pub device_id: String,
    pub day: NaiveDate,
    pub ts: DateTime<Utc>,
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
    pub vd: Option<String>,
    pub cf: Option<i32>,
    pub ac: Option<String>,
    pub rb: Option<String>,
    pub ly: Option<i32>,
}

/// Insert shape for readings: missing values are left unset instead of
/// written as null, so a night of readings without PR does not leave
/// thousands of tombstones behind.
#[derive(Debug, Clone, SerializeRow)]
pub struct ReadingWrite {
    pub device_id: String,
    pub day: NaiveDate,
    pub ts: DateTime<Utc>,
    pub v: U<f32>,
    pub i: U<f32>,
    pub p: U<f32>,
    pub pe: U<f32>,
    pub pr: U<f32>,
    pub lo: U<f32>,
    pub gc: U<f32>,
    pub gt: U<f32>,
    pub gs: U<f32>,
    pub gcs: U<f32>,
    pub el: U<f32>,
    pub sr: U<f32>,
    pub di: U<f32>,
    pub tp: U<f32>,
    pub ta: U<f32>,
    pub vd: U<String>,
    pub cf: U<i32>,
    pub ac: U<String>,
    pub rb: U<String>,
    pub ly: U<i32>,
}

pub type U<T> = scylla::value::MaybeUnset<T>;
fn u<T>(o: Option<T>) -> U<T> {
    U::from_option(o)
}

impl From<ReadingRow> for ReadingWrite {
    fn from(r: ReadingRow) -> Self {
        Self {
            device_id: r.device_id,
            day: r.day,
            ts: r.ts,
            v: u(r.v),
            i: u(r.i),
            p: u(r.p),
            pe: u(r.pe),
            pr: u(r.pr),
            lo: u(r.lo),
            gc: u(r.gc),
            gt: u(r.gt),
            gs: u(r.gs),
            gcs: u(r.gcs),
            el: u(r.el),
            sr: u(r.sr),
            di: u(r.di),
            tp: u(r.tp),
            ta: u(r.ta),
            vd: u(r.vd),
            cf: u(r.cf),
            ac: u(r.ac),
            rb: u(r.rb),
            ly: u(r.ly),
        }
    }
}

impl ReadingRow {
    pub fn from_domain(device_id: &str, r: &domain::Reading) -> Self {
        Self {
            device_id: device_id.to_owned(),
            day: domain::time::day(r.t),
            ts: ts(r.t),
            v: r.v,
            i: r.i,
            p: r.p,
            pe: r.pe,
            pr: r.pr,
            lo: r.lo,
            gc: r.gc,
            gt: r.gt,
            gs: r.gs,
            gcs: r.gcs,
            el: r.el,
            sr: r.sr,
            di: r.di,
            tp: r.tp,
            ta: r.ta,
            vd: Some(r.vd.as_str().to_owned()),
            cf: r.cf,
            ac: r.ac.clone(),
            rb: r.rb.clone(),
            ly: r.ly,
        }
    }
    pub fn into_domain(self) -> domain::Reading {
        domain::Reading {
            t: self.ts.timestamp(),
            v: self.v,
            i: self.i,
            p: self.p,
            pe: self.pe,
            pr: self.pr,
            lo: self.lo,
            gc: self.gc,
            gt: self.gt,
            gs: self.gs,
            gcs: self.gcs,
            el: self.el,
            sr: self.sr,
            di: self.di,
            tp: self.tp,
            ta: self.ta,
            vd: domain::Verdict::parse(self.vd.as_deref().unwrap_or("")),
            cf: self.cf,
            ac: self.ac,
            rb: self.rb,
            ly: self.ly,
        }
    }
}

#[derive(Debug, Clone, SerializeRow, DeserializeRow)]
pub struct SweepRow {
    pub device_id: String,
    pub month: String,
    pub ts: DateTime<Utc>,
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
    pub v: Option<Vec<f32>>,
    pub i: Option<Vec<f32>>,
}

impl SweepRow {
    pub fn from_domain(device_id: &str, s: &domain::Sweep) -> Self {
        Self {
            device_id: device_id.to_owned(),
            month: domain::time::month(s.t),
            ts: ts(s.t),
            g: s.g,
            tc: s.tc,
            voc: s.voc,
            isc: s.isc,
            pmax: s.pmax,
            vmp: s.vmp,
            imp: s.imp,
            ff: s.ff,
            rs: s.rs,
            humps: s.humps,
            pexp: s.pexp,
            ms: s.ms,
            v: Some(s.v.clone()),
            i: Some(s.i.clone()),
        }
    }
    pub fn into_domain(self) -> domain::Sweep {
        domain::Sweep {
            t: self.ts.timestamp(),
            g: self.g,
            tc: self.tc,
            voc: self.voc,
            isc: self.isc,
            pmax: self.pmax,
            vmp: self.vmp,
            imp: self.imp,
            ff: self.ff,
            rs: self.rs,
            humps: self.humps,
            pexp: self.pexp,
            ms: self.ms,
            v: self.v.unwrap_or_default(),
            i: self.i.unwrap_or_default(),
        }
    }
}

#[derive(Debug, Clone, Serialize, DeserializeRow)]
pub struct EventRow {
    pub ts: DateTime<Utc>,
    #[serde(rename = "type")]
    pub r#type: String,
    pub data: Option<String>,
}

#[derive(Debug, Clone, Default, Serialize, SerializeRow, DeserializeRow)]
pub struct RollupRow {
    pub device_id: String,
    pub day: NaiveDate,
    pub bucket: DateTime<Utc>,
    pub n: i32,
    pub p: f64,
    pub pe: f64,
    pub p_clear: f64,
    pub dust: f64,
    pub shade: f64,
    pub wiring: f64,
    pub unexplained: f64,
}

#[derive(Debug, Clone, Serialize, SerializeRow, DeserializeRow)]
pub struct LossHourRow {
    pub device_id: String,
    pub month: String,
    pub hour: DateTime<Utc>,
    pub n: i32,
    pub loss_sum: f64,
}

#[derive(Debug, Clone, Default, Serialize, SerializeRow, DeserializeRow)]
pub struct DeviceStateRow {
    pub device_id: String,
    pub last_seen: Option<DateTime<Utc>>,
    pub verdict: Option<String>,
    pub confidence: Option<i32>,
    pub action: Option<String>,
    pub robot: Option<String>,
    pub pr: Option<f64>,
    pub loss_pct: Option<f64>,
    pub p: Option<f64>,
    pub pe: Option<f64>,
    pub kwh_today: Option<f64>,
    pub kwh_lost_today: Option<f64>,
    pub day: Option<NaiveDate>,
    pub sensors: Option<String>,
}

#[derive(Debug, Clone, Serialize, SerializeRow, DeserializeRow)]
pub struct AttachmentRow {
    pub dock_id: String,
    pub slot: String,
    pub kind: Option<String>,
    pub serial: Option<String>,
    pub status: Option<String>,
    pub first_seen: Option<DateTime<Utc>>,
    pub last_seen: Option<DateTime<Utc>>,
}

#[derive(Debug, Clone, Serialize, SerializeRow, DeserializeRow)]
pub struct DeviceRow {
    pub device_id: String,
    pub kind: Option<String>,
    pub key_ver: Option<i32>,
    pub org_id: Option<String>,
    pub site_id: Option<String>,
    pub name: Option<String>,
    pub fw: Option<String>,
    pub registered_at: Option<DateTime<Utc>>,
    pub claimed_at: Option<DateTime<Utc>>,
    pub revoked: Option<bool>,
}

#[derive(Debug, Clone, Serialize, DeserializeRow)]
pub struct SiteDeviceRow {
    pub device_id: String,
    pub kind: Option<String>,
    pub name: Option<String>,
}

#[derive(Debug, Clone, Serialize, SerializeRow, DeserializeRow)]
pub struct SiteRow {
    pub site_id: String,
    pub org_id: Option<String>,
    pub name: Option<String>,
    pub city: Option<String>,
    pub lat: Option<f64>,
    pub lon: Option<f64>,
    pub system_kw: Option<f64>,
    pub tariff_inr: Option<f64>,
    pub demo: Option<bool>,
}

#[derive(Debug, Clone, DeserializeRow)]
pub struct CaseRow {
    pub site_id: String,
    pub case_id: scylla::value::CqlTimeuuid,
    pub device_id: Option<String>,
    pub opened: Option<DateTime<Utc>>,
    pub cause: Option<String>,
    pub title: Option<String>,
    pub outcome: Option<String>,
    pub steps: Option<String>,
    /// Set by people in the console; never written by the cases worker.
    pub acked_at: Option<DateTime<Utc>>,
    pub acked_by: Option<String>,
    pub notes: Option<Vec<String>>,
}

#[derive(Debug, Clone, Serialize, DeserializeRow)]
pub struct CommandRow {
    pub device_id: String,
    #[serde(serialize_with = "ser_uuid")]
    pub cmd_id: scylla::value::CqlTimeuuid,
    pub kind: Option<String>,
    pub status: Option<String>,
    pub created_at: Option<DateTime<Utc>>,
    pub created_by: Option<String>,
    pub sent_at: Option<DateTime<Utc>>,
    pub done_at: Option<DateTime<Utc>>,
    pub result: Option<String>,
}

fn ser_uuid<S: serde::Serializer>(u: &scylla::value::CqlTimeuuid, s: S) -> Result<S::Ok, S::Error> {
    s.serialize_str(&uuid::Uuid::from(*u).to_string())
}
