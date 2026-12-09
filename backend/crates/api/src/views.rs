//! Read models for the console, shaped exactly like `web/src/lib/types.ts`
//! (camelCase, timestamps in ms) so the web app renders them unchanged.

use domain::Verdict;
use serde::Serialize;

pub const DEFAULT_TARIFF: f64 = 7.0;

pub fn reason(v: Verdict) -> &'static str {
    match v {
        Verdict::Healthy => "Output matches what the sunlight should give.",
        Verdict::LowLight => "Too little sunlight to judge the panel.",
        Verdict::Cloud => "Sunlight is low and the sky data agrees: cloud. No action.",
        Verdict::Dust => "Sunlight is normal; the twin cell and the dust sensor see dust.",
        Verdict::Shade => "The I–V curve has a step: part of the panel is shaded.",
        Verdict::Wiring => {
            "Output dropped in one step while sunlight stayed steady: wiring or connector fault."
        }
        Verdict::RefFault => {
            "The panel makes more than the clean reference allows: the reference needs a wipe."
        }
        Verdict::Uncertain => "Sources disagree about the sunlight. Logging, no action.",
        Verdict::Watching => "Output is low. Waiting 10 minutes in case it is a passing cloud.",
        Verdict::Starting => "",
    }
}

pub fn needs_attention(v: Verdict) -> bool {
    v.is_fault() || v == Verdict::RefFault
}

#[derive(Serialize, Clone)]
#[serde(rename_all = "camelCase")]
pub struct SiteSummary {
    pub id: String,
    pub name: String,
    pub city: String,
    pub system_kw: f64,
    pub installer: String,
    pub live: bool,
    pub last_seen: Option<i64>,
    pub verdict: Verdict,
    pub confidence: i32,
    pub action: String,
    pub reason: String,
    pub pr: Option<f64>,
    pub loss_pct: f64,
    pub kwh_today: f64,
    pub kwh_lost_today: f64,
    pub inr_lost_per_day: f64,
    pub robot: String,
    pub next_clean_at: Option<i64>,
    pub device_id: Option<String>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ReadingView {
    pub t: i64,
    pub p: f32,
    pub pe: f32,
    pub p_clear: f32,
    pub pr: Option<f32>,
    pub gc: f32,
    pub gt: f32,
    pub gs: Option<f32>,
    pub gcs: f32,
    pub sr: Option<f32>,
    pub di: Option<f32>,
    pub tp: Option<f32>,
    pub vd: Verdict,
}

impl From<&domain::Reading> for ReadingView {
    fn from(r: &domain::Reading) -> Self {
        let s = domain::loss::split(r);
        Self {
            t: r.t * 1000,
            p: r.p.unwrap_or(0.0),
            pe: r.pe.unwrap_or(0.0),
            p_clear: s.p_clear as f32,
            pr: r.pr,
            gc: r.gc.unwrap_or(0.0),
            gt: r.gt.unwrap_or(0.0),
            gs: r.gs,
            gcs: r.gcs.unwrap_or(0.0),
            sr: r.sr,
            di: r.di,
            tp: r.tp,
            vd: r.vd,
        }
    }
}

#[derive(Serialize, Default, Clone, Copy)]
pub struct RiverBucket {
    pub t: i64,
    pub actual: f64,
    pub wiring: f64,
    pub shade: f64,
    pub dust: f64,
    pub unexplained: f64,
    pub cloud: f64,
}

#[derive(Serialize, Default)]
pub struct RiverTotals {
    pub actual: f64,
    pub wiring: f64,
    pub shade: f64,
    pub dust: f64,
    pub unexplained: f64,
    pub cloud: f64,
}

pub fn river(rows: &[store::RollupRow]) -> (Vec<RiverBucket>, RiverTotals) {
    let mut out = vec![];
    let mut tot = RiverTotals::default();
    for r in rows {
        let b = RiverBucket {
            t: r.bucket.timestamp_millis(),
            actual: r.p,
            wiring: r.wiring,
            shade: r.shade,
            dust: r.dust,
            unexplained: r.unexplained,
            cloud: (r.p_clear - r.pe).max(0.0),
        };
        let k = 0.25 / 1000.0;
        tot.actual += b.actual * k;
        tot.wiring += b.wiring * k;
        tot.shade += b.shade * k;
        tot.dust += b.dust * k;
        tot.unexplained += b.unexplained * k;
        tot.cloud += b.cloud * k;
        out.push(b);
    }
    (out, tot)
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct SweepView {
    pub t: i64,
    pub g: f32,
    pub voc: f32,
    pub isc: f32,
    pub pmax: f32,
    pub vmp: f32,
    pub imp: f32,
    pub ff: f32,
    pub rs: f32,
    pub humps: i32,
    pub pexp: f32,
    pub v: Vec<f32>,
    pub i: Vec<f32>,
}

impl From<&domain::Sweep> for SweepView {
    fn from(s: &domain::Sweep) -> Self {
        let z = |x: Option<f32>| x.unwrap_or(0.0);
        Self {
            t: s.t * 1000,
            g: z(s.g),
            voc: z(s.voc),
            isc: z(s.isc),
            pmax: z(s.pmax),
            vmp: z(s.vmp),
            imp: z(s.imp),
            ff: z(s.ff),
            rs: z(s.rs),
            humps: s.humps.unwrap_or(1),
            pexp: z(s.pexp),
            v: s.v.clone(),
            i: s.i.clone(),
        }
    }
}

#[derive(Serialize)]
pub struct SunClockCell {
    pub day: i64,
    pub hour: i64,
    pub loss: Option<f64>,
}

/// 14 days × 06:00–18:00 local grid; `day` 0 is the local day of `today_start`.
pub fn sun_clock(
    rows: &[store::LossHourRow],
    today_start: i64,
    tz_off_s: i64,
) -> Vec<SunClockCell> {
    let mut map = std::collections::HashMap::new();
    for r in rows {
        let t = r.hour.timestamp();
        let day = (t - today_start).div_euclid(86400);
        let hour = (t + tz_off_s).rem_euclid(86400) / 3600;
        if r.n > 0 {
            map.insert((day, hour), r.loss_sum / r.n as f64);
        }
    }
    let mut out = vec![];
    for day in -13..=0 {
        for hour in 6..=18 {
            out.push(SunClockCell {
                day,
                hour,
                loss: map.get(&(day, hour)).copied(),
            });
        }
    }
    out
}

#[derive(Serialize)]
pub struct Witness {
    pub layer: &'static str,
    pub name: &'static str,
    pub value: String,
    pub says: &'static str,
    pub stance: &'static str,
}

pub fn witnesses(r: Option<&domain::Reading>, v: Verdict) -> Vec<Witness> {
    let Some(r) = r else { return vec![] };
    let gc = r.gc.unwrap_or(0.0);
    let dusty = r.sr.is_some_and(|x| x < 0.95) || r.di.is_some_and(|x| x > 15.0);
    let is_dust = v == Verdict::Dust;
    let agree = |b: bool| {
        if b == is_dust {
            "supports"
        } else {
            "disagrees"
        }
    };
    let sky_ok = r.gs.map(|gs| (gs / gc.max(1.0) - 1.0).abs() < 0.35);
    let mut w = vec![
        Witness {
            layer: "clean",
            name: "Clean reference cell",
            value: format!("{} W/m²", gc.round()),
            says: if gc >= 300.0 {
                "Enough sunlight to judge the panel."
            } else {
                "Too dark to judge."
            },
            stance: if gc >= 300.0 { "supports" } else { "neutral" },
        },
        Witness {
            layer: "twin",
            name: "Twin cell",
            value: r.sr.map_or("no baseline yet".into(), |x| {
                format!("{}% of clean", (x * 100.0).round())
            }),
            says: match r.sr {
                None => "Waits for a clean to set its baseline.",
                Some(x) if x < 0.95 => "Sees less light than the clean cell: dust.",
                _ => "Reads the same as the clean cell.",
            },
            stance: r.sr.map_or("offline", |x| agree(x < 0.95)),
        },
        Witness {
            layer: "dust",
            name: "Optical dust sensor",
            value: r.di.map_or("no baseline yet".into(), |x| {
                format!("{}{}%", if x >= 0.0 { "+" } else { "" }, x.round())
            }),
            says: match r.di {
                None => "Waits for a clean to set its baseline.",
                Some(x) if x > 15.0 => "IR scatter is up: dust on the coupon.",
                _ => "Glass is clean.",
            },
            stance: r.di.map_or("offline", |x| agree(x > 15.0)),
        },
        Witness {
            layer: "sky",
            name: "Sky data",
            value: r
                .gs
                .map_or("offline".into(), |x| format!("{} W/m²", x.round())),
            says: match sky_ok {
                None => "No internet: the clear-sky model stands in.",
                Some(true) => "Agrees with the clean cell.",
                Some(false) => "Disagrees with the clean cell.",
            },
            stance: match sky_ok {
                None => "offline",
                Some(true) => "supports",
                Some(false) => "disagrees",
            },
        },
    ];
    if dusty && !is_dust {
        for x in w
            .iter_mut()
            .filter(|x| x.layer == "twin" || x.layer == "dust")
        {
            x.stance = "disagrees";
        }
    }
    w
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
pub struct CaseView {
    pub id: String,
    pub opened: i64,
    pub cause: String,
    pub title: String,
    pub steps: serde_json::Value,
    pub outcome: String,
    pub acked: Option<serde_json::Value>,
    pub notes: Vec<serde_json::Value>,
}

impl From<store::CaseRow> for CaseView {
    fn from(c: store::CaseRow) -> Self {
        Self {
            id: uuid_str(c.case_id),
            opened: c.opened.map_or(0, |t| t.timestamp_millis()),
            cause: c.cause.unwrap_or_default(),
            title: c.title.unwrap_or_default(),
            steps: c
                .steps
                .and_then(|s| serde_json::from_str(&s).ok())
                .unwrap_or_else(|| serde_json::json!([])),
            outcome: c.outcome.unwrap_or_else(|| "open".into()),
            acked: c.acked_at.map(|t| {
                serde_json::json!({ "t": t.timestamp_millis(), "by": c.acked_by.clone().unwrap_or_default() })
            }),
            notes: c
                .notes
                .unwrap_or_default()
                .iter()
                .filter_map(|n| serde_json::from_str(n).ok())
                .collect(),
        }
    }
}

fn uuid_str(u: scylla::value::CqlTimeuuid) -> String {
    uuid::Uuid::from(u).to_string()
}
