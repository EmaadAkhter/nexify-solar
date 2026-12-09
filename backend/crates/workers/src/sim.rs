//! Simulated docks for the demo fleet (SIMULATOR=on).
//!
//! Each demo site gets a virtual dock, `sim-<site>`, registered and claimed
//! like a real one. Every 10 s the simulator makes what that dock would
//! upload (readings, I–V sweeps, events) and puts it on JetStream exactly as
//! `/v1/ingest` does, so the writer, rollup and cases workers treat it like
//! real telemetry and every number in the console comes from Cassandra.
//!
//! Everything is a pure function of (site, time): soiling at 0.37 %/day
//! (IIT Gandhinagar), cloud that lowers the expected power too (weather, not
//! a fault), a shadow that returns at the same hour each day, a wiring fault
//! that is a sudden step until a technician fixes it, and robot cleans at
//! dusk once dust passes 5 %. Re-running a time range gives the same message
//! ids, so a restart never duplicates anything.

use crate::Ctx;
use crate::solar::{self, IvOpts, MODULE};
use anyhow::Result;
use domain::{DeviceEvent, Item, Reading, Sweep, Telemetry, Verdict};
use serde_json::json;
use std::time::Duration;

pub const FW: &str = "sim-0.2.0";
/// Robot cleans when dust costs this much (where a clean pays for itself).
const CLEAN_AT: f64 = 0.05;
/// The twin cell is sure about dust from here on.
const DUST_SEEN: f64 = 0.03;
const BACKFILL_DAYS: i64 = 14;
const PAST_STEP: i64 = 300;

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Cleaning {
    /// Robot on the rail: cleans at dusk the day dust reaches [`CLEAN_AT`].
    Robot { mist: bool },
    /// No robot: site staff wash the panels every `every` days, at 07:30.
    Staff { every: i64 },
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Wiring {
    /// Days between faults; the fault starts at 11:20 on day 0 of the cycle.
    pub cycle: i64,
    /// Fixed at 10:00 on this day of the cycle.
    pub fixed_on: i64,
}

#[derive(Debug, Clone)]
pub struct DemoSite {
    pub id: &'static str,
    pub name: &'static str,
    pub city: &'static str,
    pub lat: f64,
    pub lon: f64,
    pub kw: f64,
    pub tariff: f64,
    pub cloudiness: f64,
    pub soil_per_day: f64,
    pub cleaning: Cleaning,
    /// A shadow between 15:00 and 16:30 every day (a neighbour's water tank).
    pub shade: bool,
    pub wiring: Option<Wiring>,
    /// Sky data reads this much brighter than the clean cell (sources disagree).
    pub sky_bias: f64,
}

pub fn demo_sites() -> Vec<DemoSite> {
    let s = |id, name, city, lat, lon, kw| DemoSite {
        id,
        name,
        city,
        lat,
        lon,
        kw,
        tariff: 7.0,
        cloudiness: 0.1,
        soil_per_day: 0.0037,
        cleaning: Cleaning::Robot { mist: false },
        shade: false,
        wiring: None,
        sky_bias: 1.0,
    };
    vec![
        DemoSite {
            cleaning: Cleaning::Staff { every: 24 },
            tariff: 8.5,
            ..s(
                "aarohi-residency",
                "Aarohi Residency, Wing B",
                "Pune",
                18.52,
                73.86,
                8.0,
            )
        },
        DemoSite {
            wiring: Some(Wiring {
                cycle: 9,
                fixed_on: 3,
            }),
            cloudiness: 0.05,
            tariff: 9.0,
            ..s(
                "vidarbha-cold-store",
                "Vidarbha Cold Store",
                "Nagpur",
                21.15,
                79.09,
                10.0,
            )
        },
        DemoSite {
            shade: true,
            cloudiness: 0.05,
            ..s(
                "kothari-house",
                "Kothari house",
                "Ahmedabad",
                23.02,
                72.57,
                5.0,
            )
        },
        DemoSite {
            soil_per_day: 0.006,
            cleaning: Cleaning::Robot { mist: true },
            tariff: 9.0,
            ..s(
                "indus-warehouse",
                "Indus Logistics warehouse",
                "Indore",
                22.72,
                75.86,
                10.0,
            )
        },
        DemoSite {
            cloudiness: 0.55,
            ..s(
                "greenfield-school",
                "Greenfield Public School",
                "Jaipur",
                26.91,
                75.79,
                10.0,
            )
        },
        DemoSite {
            soil_per_day: 0.0045,
            ..s("sai-clinic", "Sai Clinic", "Hyderabad", 17.39, 78.49, 3.0)
        },
        DemoSite {
            sky_bias: 1.32,
            cloudiness: 0.2,
            ..s(
                "bandra-bakery",
                "Bandra Bakehouse",
                "Mumbai",
                19.06,
                72.84,
                4.0,
            )
        },
        DemoSite {
            ..s(
                "patil-farmhouse",
                "Patil farmhouse",
                "Nashik",
                20.0,
                73.79,
                6.0,
            )
        },
        DemoSite {
            soil_per_day: 0.003,
            cloudiness: 0.15,
            ..s(
                "seaview-hostel",
                "Seaview Girls' Hostel",
                "Visakhapatnam",
                17.69,
                83.22,
                9.0,
            )
        },
        DemoSite {
            cloudiness: 0.75,
            ..s(
                "backwater-homestay",
                "Backwater Homestay",
                "Kochi",
                9.93,
                76.27,
                3.0,
            )
        },
    ]
}

pub fn device_id(site: &DemoSite) -> String {
    format!("sim-{}", site.id)
}

fn hash(s: &str) -> u32 {
    let mut h: u32 = 2166136261;
    for b in s.bytes() {
        h ^= b as u32;
        h = h.wrapping_mul(16777619);
    }
    h
}

/// Small seeded generator (mulberry32), same as the web demo.
struct Rng(u32);
impl Rng {
    fn new(seed: &str) -> Self {
        Rng(hash(seed))
    }
    fn next(&mut self) -> f64 {
        self.0 = self.0.wrapping_add(0x6d2b79f5);
        let mut t = self.0;
        t = (t ^ (t >> 15)).wrapping_mul(1 | t);
        t = t.wrapping_add((t ^ (t >> 7)).wrapping_mul(61 | t)) ^ t;
        ((t ^ (t >> 14)) as f64) / 4294967296.0
    }
}

/// One site's virtual dock. `tz` is the site's offset from UTC in seconds.
pub struct Dock {
    pub site: DemoSite,
    pub tz: i64,
    phase: i64,
    /// Cleans started from the console, and stops (unix seconds).
    pub manual: Vec<i64>,
    pub aborts: Vec<i64>,
}

#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct Losses {
    pub dust: f64,
    pub shade: f64,
    pub wiring: f64,
    pub unexplained: f64,
}

/// A robot clean in progress: robot state at time t.
#[derive(Debug, Clone, Copy, PartialEq)]
struct CleanRun {
    start: i64,
    misted: bool,
    /// Stopped from the console: driving back to the dock.
    homing: bool,
}

const CLEAN_HOUR: f64 = 18.0;
const CLEAN_S: i64 = 900;
const STAFF_HOUR: f64 = 7.5;
const STAFF_S: i64 = 1800;

impl Dock {
    pub fn new(site: DemoSite, tz_offset_min: i64) -> Self {
        let phase = (hash(site.id) % 97) as i64;
        Self {
            site,
            tz: tz_offset_min * 60,
            phase,
            manual: vec![],
            aborts: vec![],
        }
    }

    /// Local day number (days since 1970-01-01 in site time).
    fn day(&self, t: i64) -> i64 {
        (t + self.tz).div_euclid(86400)
    }
    fn day_start(&self, day: i64) -> i64 {
        day * 86400 - self.tz
    }
    fn hour(&self, t: i64) -> f64 {
        (t + self.tz).rem_euclid(86400) as f64 / 3600.0
    }

    /// Days in one dust cycle and the cycle day on which cleaning happens.
    fn cycle(&self) -> (i64, i64, f64, i64) {
        match self.site.cleaning {
            Cleaning::Robot { .. } => {
                let days = (CLEAN_AT / self.site.soil_per_day).ceil() as i64;
                (days + 1, days, CLEAN_HOUR, CLEAN_S)
            }
            Cleaning::Staff { every } => (every, 0, STAFF_HOUR, STAFF_S),
        }
    }

    /// Start of the last scheduled clean at or before `t`.
    fn sched_last(&self, t: i64) -> i64 {
        let (period, on, hour, _) = self.cycle();
        let d = self.day(t);
        let k = (d + self.phase).rem_euclid(period);
        let mut back = (k - on).rem_euclid(period);
        let start_today = self.day_start(d) + (hour * 3600.0) as i64;
        if back == 0 && t < start_today {
            back = period;
        }
        self.day_start(d - back) + (hour * 3600.0) as i64
    }

    /// Start of the latest clean (scheduled or from the console) at or before `t`.
    fn latest_start(&self, t: i64) -> i64 {
        let m = self.manual.iter().copied().filter(|&m| m <= t).max();
        self.sched_last(t).max(m.unwrap_or(i64::MIN))
    }

    fn run_len(&self, start: i64) -> i64 {
        if self.manual.contains(&start) {
            CLEAN_S
        } else {
            self.cycle().3
        }
    }

    /// When the clean that began at `start` was stopped, if it was.
    fn abort_of(&self, start: i64) -> Option<i64> {
        let len = self.run_len(start);
        self.aborts
            .iter()
            .copied()
            .find(|&a| a >= start && a < start + len)
    }

    /// Start of the last clean that was not stopped part-way (in progress counts).
    fn last_clean(&self, t: i64) -> i64 {
        let mut s = self.latest_start(t);
        for _ in 0..64 {
            match self.abort_of(s) {
                Some(a) if a <= t => s = self.latest_start(s - 1),
                _ => break,
            }
        }
        s
    }

    fn clean_run(&self, t: i64) -> Option<CleanRun> {
        // Staff washes happen before sunrise matters; the dock only sees the result.
        let Cleaning::Robot { mist } = self.site.cleaning else {
            return None;
        };
        let s = self.latest_start(t);
        if t >= s + self.run_len(s) {
            return None;
        }
        match self.abort_of(s) {
            Some(a) if a <= t => (t < a + 60).then_some(CleanRun {
                start: s,
                misted: mist,
                homing: true,
            }),
            _ => Some(CleanRun {
                start: s,
                misted: mist,
                homing: false,
            }),
        }
    }

    /// Dust loss fraction at `t` (0 right after a clean finishes).
    pub fn dust(&self, t: i64) -> f64 {
        let s = self.last_clean(t);
        let len = self.run_len(s);
        if t < s + len {
            // Mid-clean: dust still on until the robot is back.
            let prev = self.last_clean(s - 1);
            return self.site.soil_per_day * (s - prev - self.run_len(prev)).max(0) as f64
                / 86400.0;
        }
        self.site.soil_per_day * (t - s - len) as f64 / 86400.0
    }

    /// A console command, as the dock's firmware would handle it.
    /// Returns (status, result) for the `command` event.
    pub fn apply(&mut self, kind: &str, now: i64) -> (&'static str, &'static str) {
        if !matches!(self.site.cleaning, Cleaning::Robot { .. }) {
            return ("failed", "This site has no cleaning robot.");
        }
        let running = self.clean_run(now).is_some_and(|r| !r.homing);
        match kind {
            "clean" if running => ("failed", "The robot is already cleaning."),
            "clean" => {
                self.manual.push(now);
                ("done", "Robot started a clean.")
            }
            "stop" if running => {
                self.aborts.push(now);
                ("done", "Robot stopped and is going back to the dock.")
            }
            "stop" => ("failed", "The robot is already parked."),
            _ => ("failed", "Unknown command."),
        }
    }

    fn wiring_fault(&self, t: i64) -> bool {
        let Some(w) = self.site.wiring else {
            return false;
        };
        let c = (self.day(t) + self.phase).rem_euclid(w.cycle);
        let h = self.hour(t);
        (c == 0 && h >= 11.0 + 20.0 / 60.0)
            || (c > 0 && c < w.fixed_on)
            || (c == w.fixed_on && h < 10.0)
    }

    pub fn losses(&self, t: i64) -> Losses {
        let h = self.hour(t);
        let mut l = Losses {
            dust: self.dust(t),
            ..Default::default()
        };
        if self.site.shade && (15.0..16.5).contains(&h) {
            l.shade = 0.32 * (((h - 15.0) / 1.5) * std::f64::consts::PI).sin().powf(0.6);
        }
        if self.wiring_fault(t) {
            l.wiring = 0.34;
        }
        if self.site.sky_bias > 1.1 {
            l.unexplained = 0.07;
        }
        l
    }

    /// Cloud factor (1 clear … ~0.1 overcast) for this local day and hour.
    fn cloud(&self, t: i64) -> f64 {
        let c = self.site.cloudiness;
        if c <= 0.0 {
            return 1.0;
        }
        let mut r = Rng::new(&format!("{}{}", self.site.id, self.day(t)));
        let ph = [
            r.next() * std::f64::consts::TAU,
            r.next() * std::f64::consts::TAU,
            r.next() * std::f64::consts::TAU,
        ];
        let fr = [0.9 + r.next(), 2.3 + r.next() * 2.0, 5.0 + r.next() * 4.0];
        let h = self.hour(t);
        let mut s = 0.0;
        for k in 0..3 {
            s += (h * fr[k] + ph[k]).sin() / (k + 1) as f64;
        }
        let x = (0.5 + s * 0.55).clamp(0.0, 1.0);
        1.0 - c * x.powf(1.5) * 0.9
    }

    fn gcs(&self, t: i64) -> f64 {
        solar::clear_sky_poa(t as f64, self.site.lat, self.site.lon, 18.0, 180.0)
    }

    /// What the dock decides from what it sees (firmware rule order).
    fn verdict(
        &self,
        gc: f64,
        gcs: f64,
        l: &Losses,
        run: Option<CleanRun>,
    ) -> (Verdict, i32, &'static str) {
        if run.is_some_and(|r| !r.homing) {
            return (Verdict::Dust, 90, "cleaning");
        }
        if gc < 300.0 {
            return (Verdict::LowLight, 0, "none");
        }
        if l.wiring > 0.0 {
            return (Verdict::Wiring, 80, "call_installer");
        }
        if l.dust >= CLEAN_AT {
            return (Verdict::Dust, 90, "clean_scheduled");
        }
        if self.site.shade {
            return (Verdict::Shade, 80, "check_shade");
        }
        // Sources disagree about the sunlight: the dock will not blame dust.
        if self.site.sky_bias > 1.1 {
            return (Verdict::Uncertain, 35, "none");
        }
        if l.dust >= DUST_SEEN {
            return (Verdict::Dust, (70.0 + l.dust * 300.0) as i32, "none");
        }
        if gc < 0.75 * gcs {
            return (Verdict::Cloud, 85, "none");
        }
        (Verdict::Healthy, 90, "none")
    }

    fn robot(&self, t: i64, run: Option<CleanRun>) -> &'static str {
        let Some(r) = run else { return "docked" };
        if r.homing {
            return "homing";
        }
        let m = (t - r.start) / 60;
        match (m, r.misted) {
            (0..=3, _) => "dry_out",
            (4..=7, _) => "dry_back",
            (8, _) => "checking",
            (9..=11, true) => "mist_out",
            (_, true) => "mist_back",
            _ => "docked",
        }
    }

    pub fn reading(&self, t: i64) -> Reading {
        let mut r = Rng::new(&format!("{}r{t}", self.site.id));
        let h = self.hour(t);
        let el = solar::sun_position(t as f64, self.site.lat, self.site.lon).elevation;
        let gcs = self.gcs(t);
        let gc = gcs * self.cloud(t);
        let tc = 25.0 + gc * 0.03;
        let ta = 22.0 + 9.0 * (((h - 9.0) / 12.0) * std::f64::consts::PI).sin().max(-0.3);
        let watts = self.site.kw * 1000.0 * 0.86;
        let pe = watts * gc / 1000.0 * (1.0 - 0.004 * (tc - 25.0));
        let l = self.losses(t);
        let noise = 1.0 + (r.next() - 0.5) * 0.012;
        let p = (pe
            * (1.0 - l.dust)
            * (1.0 - l.shade)
            * (1.0 - l.wiring)
            * (1.0 - l.unexplained)
            * noise)
            .max(0.0);
        let pr = (gc > 300.0).then(|| p / pe);
        let run = self.clean_run(t);
        let (vd, cf, ac) = self.verdict(gc, gcs, &l, run);
        let vstr = 380.0 * (1.0 - 0.0035 * (tc - 25.0));
        let v = if p > 1.0 { vstr } else { 0.0 };
        let f = |x: f64| Some(x as f32);
        Reading {
            t,
            v: f(v),
            i: f(if v > 0.0 { p / v } else { 0.0 }),
            p: f(p),
            pe: f(pe),
            pr: pr.map(|x| x as f32),
            lo: pr.map(|x| ((1.0 - x) * 100.0).max(0.0) as f32),
            gc: f(gc),
            gt: f(gc * (1.0 - l.dust * 1.05)),
            gs: f(gc * self.site.sky_bias * (1.0 + (r.next() - 0.5) * 0.08)),
            gcs: f(gcs),
            el: f(el),
            sr: (gc > 150.0).then_some((1.0 - l.dust * 1.05) as f32),
            di: f(l.dust * 560.0 + (r.next() - 0.5) * 2.0),
            tp: f(tc - 2.0),
            ta: f(ta),
            vd,
            cf: Some(cf),
            ac: Some(ac.into()),
            rb: Some(self.robot(t, run).into()),
            ly: Some(4),
        }
    }

    pub fn sweep(&self, t: i64) -> Option<Sweep> {
        let gc = self.gcs(t) * self.cloud(t);
        if gc < 200.0 {
            return None;
        }
        let tc = 25.0 + gc * 0.03;
        let l = self.losses(t);
        let scale = 1.0 - l.dust;
        let m = solar::Module {
            isc: MODULE.isc * scale,
            imp: MODULE.imp * scale,
            ..MODULE
        };
        let shaded = l.shade > 0.02;
        let wired = l.wiring > 0.0;
        let opts = IvOpts {
            g: gc,
            t_cell: tc,
            points: 80,
            shade_fraction: if shaded { 1.0 / 3.0 } else { 0.0 },
            shade_level: 0.4,
            extra_rs: if wired { 0.35 } else { 0.0 },
        };
        let (v, i) = solar::iv_curve(m, opts);
        let s = solar::summarise_iv(&v, &i);
        let (rv, ri) = solar::iv_curve(
            MODULE,
            IvOpts {
                shade_fraction: 0.0,
                extra_rs: 0.0,
                ..opts
            },
        );
        let reference = solar::summarise_iv(&rv, &ri);
        let f = |x: f64| Some(x as f32);
        let r2 = |x: &f64| (x * 100.0).round() as f32 / 100.0;
        Some(Sweep {
            t,
            g: f(gc),
            tc: f(tc),
            voc: f(s.voc),
            isc: f(s.isc),
            pmax: f(s.pmax),
            vmp: f(s.vmp),
            imp: f(s.imp),
            ff: f(s.ff),
            rs: f(if wired { 0.77 } else { 0.42 }),
            humps: Some(if shaded { 2 } else { 1 }),
            pexp: f(reference.pmax),
            ms: Some(120),
            v: v.iter().map(r2).collect(),
            i: i.iter().map(r2).collect(),
        })
    }

    /// Events that happen at fixed times in [t0, t1): cleans, recoveries, repairs.
    pub fn scheduled_events(&self, t0: i64, t1: i64) -> Vec<DeviceEvent> {
        let mut out = vec![];
        let (period, on, hour, _) = self.cycle();
        let mut starts: Vec<(i64, bool)> = vec![];
        for d in self.day(t0) - 1..=self.day(t1) {
            if (d + self.phase).rem_euclid(period) == on {
                starts.push((self.day_start(d) + (hour * 3600.0) as i64, false));
            }
        }
        starts.extend(self.manual.iter().map(|&m| (m, true)));
        for (s, manual) in starts {
            if s < t0 - 2 * 86400 || s >= t1 {
                continue;
            }
            let len = self.run_len(s);
            let before = self.dust(s);
            let (trigger, misted) = match self.site.cleaning {
                Cleaning::Robot { .. } if manual => {
                    ("console", self.clean_run(s).is_some_and(|r| r.misted))
                }
                Cleaning::Robot { mist } => ("dust", mist),
                Cleaning::Staff { .. } => ("staff", true),
            };
            out.push(DeviceEvent {
                t: s,
                kind: "clean_start".into(),
                data: json!({ "trigger": trigger, "pr": round2(1.0 - before) }),
            });
            if let Some(a) = self.abort_of(s) {
                out.push(DeviceEvent {
                    t: a,
                    kind: "clean_abort".into(),
                    data: json!({ "reason": "Stopped from the console" }),
                });
                out.push(DeviceEvent {
                    t: a + 60,
                    kind: "clean_done".into(),
                    data: json!({ "duration_s": a - s, "aborted": true, "misted": false }),
                });
                continue;
            }
            out.push(DeviceEvent {
                t: s + len,
                kind: "clean_done".into(),
                data: json!({ "duration_s": len, "misted": misted, "water_l": if misted { 0.6 } else { 0.0 } }),
            });
            // Judge the result in good light: half an hour later if it is
            // mid-morning to mid-afternoon, else 10:00 the next sunny morning.
            let soon = s + len + 1800;
            let check = if (9.0..15.0).contains(&self.hour(soon)) {
                soon
            } else {
                let d = self.day(s + len);
                let ten = self.day_start(d) + 10 * 3600;
                if ten > s + len { ten } else { ten + 86400 }
            };
            out.push(DeviceEvent {
                t: check,
                kind: "recovery".into(),
                data: json!({ "recovered": true, "pre_pr": round2(1.0 - before), "post_pr": round2(0.99 - self.dust(check)) }),
            });
        }
        for d in self.day(t0)..=self.day(t1) {
            // The dock re-reports its hardware every morning.
            out.extend(
                self.inventory(self.day_start(d) + 6 * 3600)
                    .into_iter()
                    .filter(|e| e.kind == "inventory"),
            );
            if let Some(w) = self.site.wiring {
                let c = (d + self.phase).rem_euclid(w.cycle);
                if c == w.fixed_on {
                    out.push(DeviceEvent {
                        t: self.day_start(d) + 10 * 3600,
                        kind: "service".into(),
                        data: json!({ "note": "Technician re-crimped the MC4 connector on string 2.", "post_pr": 0.98 }),
                    });
                }
            }
        }
        out.retain(|e| e.t >= t0 && e.t < t1);
        out
    }

    /// What the dock reports at boot: its sensors and control box.
    pub fn inventory(&self, t: i64) -> Vec<DeviceEvent> {
        let mac = format!("{:08X}", hash(self.site.id));
        let mac = format!("24:6F:28:{}:{}:{}", &mac[0..2], &mac[2..4], &mac[4..6]);
        let rom = |k: u32| format!("28FF{:08X}0{k}", hash(self.site.id) ^ k);
        let mut items = vec![
            json!({"slot":"ina226","kind":"power","serial":"0x40","status":"ok"}),
            json!({"slot":"ads1115","kind":"adc","serial":"0x48","status":"ok"}),
            json!({"slot":"ds18b20:0","kind":"temp","serial":rom(0),"status":"ok"}),
            json!({"slot":"ds18b20:1","kind":"temp","serial":rom(1),"status":"ok"}),
        ];
        if matches!(self.site.cleaning, Cleaning::Robot { .. }) {
            items.push(json!({"slot":"box","kind":"controlbox","serial":mac,"status":"ok"}));
        }
        vec![
            DeviceEvent {
                t,
                kind: "boot".into(),
                data: json!({}),
            },
            DeviceEvent {
                t: t + 1,
                kind: "inventory".into(),
                data: json!({ "items": items }),
            },
        ]
    }
}

fn round2(x: f64) -> f64 {
    (x * 100.0).round() / 100.0
}

fn is_fault(v: Verdict) -> bool {
    matches!(
        v,
        Verdict::Dust | Verdict::Shade | Verdict::Wiring | Verdict::RefFault
    )
}

/// Everything the dock would upload for [t0, t1), readings every `step` s.
/// `prev` is the last verdict reported before t0 (for change events).
pub fn batch(dock: &Dock, t0: i64, t1: i64, step: i64, prev: &mut Verdict) -> Vec<Item> {
    let mut items = vec![];
    let mut t = t0.div_euclid(step) * step;
    if t < t0 {
        t += step;
    }
    // Sweeps every 15 minutes when there is light (hourly in the backfill).
    let sweep_every = if step >= PAST_STEP { 3600 } else { 900 };
    while t < t1 {
        let el = solar::sun_position(t as f64, dock.site.lat, dock.site.lon).elevation;
        if el > -3.0 {
            let r = dock.reading(t);
            // Night and dusk say nothing new about the panel.
            if r.vd != Verdict::LowLight && r.vd != *prev && (is_fault(r.vd) || is_fault(*prev)) {
                items.push(Item::Event(DeviceEvent {
                    t,
                    kind: "verdict".into(),
                    data: json!({ "from": prev.as_str(), "to": r.vd.as_str(), "reason": crate_reason(r.vd, &r) }),
                }));
            }
            if r.vd != Verdict::LowLight {
                *prev = r.vd;
            }
            items.push(Item::Reading(r));
            if t % sweep_every == 0
                && let Some(s) = dock.sweep(t)
            {
                items.push(Item::Sweep(s));
            }
        }
        t += step;
    }
    items.extend(dock.scheduled_events(t0, t1).into_iter().map(Item::Event));
    // In time order, as a dock uploads them: the cases worker reads events
    // in sequence, so a clean must come before the next dust verdict.
    items.sort_by_key(Item::t);
    items
}

fn crate_reason(v: Verdict, r: &Reading) -> String {
    let lo = r.lo.unwrap_or(0.0);
    match v {
        Verdict::Dust => format!("Output {lo:.1}% below what the sunlight should give; twin cell and dust sensor both see dust."),
        Verdict::Shade => "Output dips between 15:00 and 16:30 every day and the I–V curve has a bypass-diode step.".into(),
        Verdict::Wiring => format!("Output fell {lo:.0}% in one step while sunlight stayed steady."),
        _ => String::new(),
    }
}

/// Register, claim and name the demo sites in `org`. Idempotent.
pub async fn ensure_sites(ctx: &Ctx, org: &str) -> Result<()> {
    ctx.store.ensure_org(org, org).await?;
    for s in demo_sites() {
        let dev = device_id(&s);
        // Keep edits made in the console (name, tariff…): only create once.
        if ctx.store.site(s.id).await?.is_none() {
            ctx.store
                .put_site(&store::SiteRow {
                    site_id: s.id.into(),
                    org_id: Some(org.into()),
                    name: Some(s.name.into()),
                    city: Some(s.city.into()),
                    lat: Some(s.lat),
                    lon: Some(s.lon),
                    system_kw: Some(s.kw),
                    tariff_inr: Some(s.tariff),
                    demo: Some(true),
                })
                .await?;
        }
        ctx.store.register_device(&dev, "dock", 1).await?;
        if ctx
            .store
            .device(&dev)
            .await?
            .is_some_and(|d| d.org_id.is_none())
        {
            ctx.store
                .claim_device(&dev, org, s.id, "Sensor head (simulated)")
                .await?;
        }
    }
    Ok(())
}

async fn publish(ctx: &Ctx, dev: &str, items: Vec<Item>) -> Result<()> {
    let rx = domain::time::now();
    for chunk in items.chunks(500) {
        let mut msgs = Vec::with_capacity(chunk.len());
        for item in chunk {
            let tel = Telemetry {
                device_id: dev.to_owned(),
                fw: Some(FW.into()),
                rx,
                item: item.clone(),
            };
            msgs.push((
                domain::subjects::for_item(item, dev),
                crate::bus::item_msg_id(dev, item),
                serde_json::to_vec(&tel)?,
            ));
        }
        ctx.bus.publish_many(msgs).await?;
    }
    Ok(())
}

/// Run the simulator: backfill what is missing (up to 14 days), then upload
/// every 10 s like a real dock.
pub async fn run(ctx: Ctx) -> Result<()> {
    let Some(org) = ctx.settings.sim_org.clone() else {
        anyhow::bail!("SIMULATOR=on needs CONSOLE_ORG to know whose console the demo sites go in");
    };
    ensure_sites(&ctx, &org).await?;
    let step = ctx.settings.sample_s.max(1);
    let mut docks: Vec<Dock> = demo_sites()
        .into_iter()
        .map(|s| Dock::new(s, ctx.settings.tz_offset_min))
        .collect();
    // Console cleans and stops are history the physics depends on: reload
    // them from the dock's own events.
    for d in docks.iter_mut() {
        for e in ctx.store.recent_events(&device_id(&d.site), 1000).await? {
            let t = e.ts.timestamp();
            let data: serde_json::Value = e
                .data
                .as_deref()
                .and_then(|x| serde_json::from_str(x).ok())
                .unwrap_or_default();
            match e.r#type.as_str() {
                "clean_start"
                    if data.get("trigger").and_then(|v| v.as_str()) == Some("console") =>
                {
                    d.manual.push(t)
                }
                "clean_abort" => d.aborts.push(t),
                _ => {}
            }
        }
    }
    let now = domain::time::now();
    let mut cursor = Vec::with_capacity(docks.len());
    for d in &docks {
        let dev = device_id(&d.site);
        let last = ctx
            .store
            .state(&dev)
            .await?
            .and_then(|s| s.last_seen)
            .map(|t| t.timestamp());
        let today = d.day_start(d.day(now));
        let floor = today - (BACKFILL_DAYS - 1) * 86400;
        let from = last.map_or(floor, |l| (l + 1).max(floor));
        let mut prev = if from > floor {
            d.reading(from - step).vd
        } else {
            Verdict::Healthy
        };
        if last.is_none() {
            publish(
                &ctx,
                &dev,
                d.inventory(from).into_iter().map(Item::Event).collect(),
            )
            .await?;
        }
        // Past days at 5-minute resolution, today at the live rate.
        let split = today.max(from);
        let mut items = batch(d, from, split, PAST_STEP, &mut prev);
        items.extend(batch(d, split, now, step, &mut prev));
        let n = items.len();
        publish(&ctx, &dev, items).await?;
        tracing::info!(device = %dev, items = n, "simulator caught up");
        cursor.push((now, prev));
    }
    let mut tick = tokio::time::interval(Duration::from_secs(step as u64));
    tick.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
    loop {
        tick.tick().await;
        let now = domain::time::now();
        for (d, (from, prev)) in docks.iter_mut().zip(cursor.iter_mut()) {
            if now <= *from {
                continue;
            }
            let dev = device_id(&d.site);
            let mut items = batch(d, *from, now, step, prev);
            // Commands ride back on the upload reply for a real dock; here we
            // take them from the same queue and report the outcome the same way.
            match ctx.store.take_commands(&dev).await {
                Ok(cmds) => {
                    for c in cmds {
                        let (status, result) = d.apply(c.kind.as_deref().unwrap_or(""), now);
                        tracing::info!(device = %dev, kind = ?c.kind, status, "simulator command");
                        items.push(Item::Event(DeviceEvent {
                            t: now,
                            kind: "command".into(),
                            data: json!({ "id": uuid::Uuid::from(c.cmd_id).to_string(), "kind": c.kind, "status": status, "result": result }),
                        }));
                    }
                }
                Err(e) => tracing::warn!(device = %dev, "commands unavailable: {e:#}"),
            }
            if let Err(e) = publish(&ctx, &dev, items).await {
                tracing::warn!(device = %dev, "simulator publish failed: {e:#}");
                continue;
            }
            *from = now;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn dock(id: &str) -> Dock {
        let s = demo_sites().into_iter().find(|s| s.id == id).unwrap();
        Dock::new(s, 330)
    }

    const NOON: i64 = 1_765_262_700; // 2025-12-09 12:15 IST

    #[test]
    fn dust_grows_and_resets_after_clean() {
        let d = dock("patil-farmhouse");
        let last = d.last_clean(NOON);
        assert!(last <= NOON);
        // Right after the clean finishes the glass is clean…
        assert!(d.dust(last + CLEAN_S + 60) < 0.001);
        // …and never passes the clean line by more than a day's soiling.
        for k in 0..40 {
            let t = NOON + k * 86400;
            assert!(
                d.dust(t) < CLEAN_AT + 0.0037 * 1.5,
                "day {k}: {}",
                d.dust(t)
            );
        }
    }

    #[test]
    fn noon_reading_is_sane() {
        let d = dock("seaview-hostel");
        let r = d.reading(NOON);
        let pe = r.pe.unwrap() as f64;
        assert!(pe > 3000.0 && pe < 9000.0, "{pe}");
        assert!(r.p.unwrap() <= r.pe.unwrap() * 1.01);
        assert!(r.pr.is_some());
    }

    #[test]
    fn wiring_fault_comes_and_goes() {
        let d = dock("vidarbha-cold-store");
        let faulty = (0..9).filter(|k| d.wiring_fault(NOON + k * 86400)).count();
        assert_eq!(faulty, 3);
        let r = (0..9)
            .map(|k| d.reading(NOON + k * 86400))
            .find(|r| r.vd == Verdict::Wiring)
            .unwrap();
        assert!(r.lo.unwrap() > 30.0);
    }

    #[test]
    fn batch_is_deterministic_and_emits_cleans() {
        let d = dock("indus-warehouse");
        let (mut a, mut b) = (Verdict::Healthy, Verdict::Healthy);
        let t0 = NOON - 12 * 86400;
        let x = batch(&d, t0, NOON, PAST_STEP, &mut a);
        let y = batch(&d, t0, NOON, PAST_STEP, &mut b);
        assert_eq!(x, y);
        let cleans = x
            .iter()
            .filter(|i| matches!(i, Item::Event(e) if e.kind == "clean_start"))
            .count();
        assert!(cleans >= 1, "a 10-day cycle must clean within 12 days");
        assert!(x.iter().any(|i| matches!(i, Item::Sweep(_))));
    }

    #[test]
    fn console_clean_resets_dust_and_stop_does_not() {
        let mut d = dock("aarohi-residency");
        assert_eq!(
            d.apply("clean", NOON).0,
            "failed",
            "staff site has no robot"
        );
        let mut d2 = dock("patil-farmhouse");
        let t = d2.sched_last(NOON) + 9 * 86400; // well into the cycle
        let before = d2.dust(t);
        assert!(before > 0.02);
        assert_eq!(d2.apply("clean", t), ("done", "Robot started a clean."));
        assert_eq!(d2.apply("clean", t + 10).0, "failed");
        assert_eq!(d2.reading(t + 30).rb.as_deref(), Some("dry_out"));
        assert!(d2.dust(t + CLEAN_S + 60) < 0.001);
        // A second clean, stopped part-way: dust keeps growing from the first.
        let t2 = t + 3 * 86400;
        d2.apply("clean", t2);
        assert_eq!(d2.apply("stop", t2 + 120).0, "done");
        assert_eq!(d2.reading(t2 + 150).rb.as_deref(), Some("homing"));
        assert_eq!(d2.reading(t2 + 300).rb.as_deref(), Some("docked"));
        assert!(d2.dust(t2 + 600) > 0.009);
        let ev = d2.scheduled_events(t, t2 + 3600);
        assert!(ev.iter().any(|e| e.kind == "clean_abort"));
        assert!(ev.iter().any(|e| e.kind == "recovery" && e.t > t));
        d = dock("indus-warehouse");
        assert_eq!(d.apply("stop", NOON).0, "failed");
    }

    #[test]
    fn shade_only_in_the_afternoon() {
        let d = dock("kothari-house");
        assert_eq!(d.losses(NOON).shade, 0.0);
        let t = NOON + (3.5 * 3600.0) as i64; // 15:45
        assert!(d.losses(t).shade > 0.25);
        assert_eq!(d.sweep(t).unwrap().humps, Some(2));
    }
}
