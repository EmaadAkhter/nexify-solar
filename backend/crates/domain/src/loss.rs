//! Loss attribution: how many watts of each reading went to which cause.
//! Mirrors the console's loss river (and the old SQL `river_buckets`):
//!
//! * `p_clear` is what a clear sky would give: `max(pe, pe·gcs/gc)` when the
//!   clean cell sees light. `p_clear − pe` is weather, not a fault.
//! * `pe − p` (the gap to expected) is charged to the verdict when it is
//!   dust, shade or wiring; otherwise to "unexplained" if over 3 % of `pe`.

use crate::{Reading, Verdict};
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct Split {
    pub p: f64,
    pub pe: f64,
    pub p_clear: f64,
    pub dust: f64,
    pub shade: f64,
    pub wiring: f64,
    pub unexplained: f64,
}

pub fn split(r: &Reading) -> Split {
    let p = r.p.unwrap_or(0.0).max(0.0) as f64;
    let pe = r.pe.unwrap_or(0.0).max(0.0) as f64;
    let gc = r.gc.unwrap_or(0.0) as f64;
    let gcs = r.gcs.unwrap_or(0.0) as f64;
    let p_clear = if gc > 30.0 {
        pe.max(pe * gcs / gc)
    } else {
        0.0
    };
    let gap = (pe - p).max(0.0);
    let mut s = Split {
        p,
        pe,
        p_clear,
        ..Default::default()
    };
    match r.vd {
        Verdict::Dust => s.dust = gap,
        Verdict::Shade => s.shade = gap,
        Verdict::Wiring => s.wiring = gap,
        _ if gap > 0.03 * pe => s.unexplained = gap,
        _ => {}
    }
    s
}

/// Running average of splits over one bucket.
#[derive(Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct Agg {
    pub n: i32,
    pub sum: Split,
    /// Sum of `lo` (loss %) over readings that had a PR.
    pub loss_sum: f64,
    pub loss_n: i32,
}

impl Agg {
    pub fn add(&mut self, r: &Reading) {
        let s = split(r);
        self.n += 1;
        self.sum.p += s.p;
        self.sum.pe += s.pe;
        self.sum.p_clear += s.p_clear;
        self.sum.dust += s.dust;
        self.sum.shade += s.shade;
        self.sum.wiring += s.wiring;
        self.sum.unexplained += s.unexplained;
        if let (Some(lo), Some(_)) = (r.lo, r.pr) {
            self.loss_sum += lo as f64;
            self.loss_n += 1;
        }
    }
    pub fn mean(&self) -> Split {
        if self.n == 0 {
            return Split::default();
        }
        let n = self.n as f64;
        Split {
            p: self.sum.p / n,
            pe: self.sum.pe / n,
            p_clear: self.sum.p_clear / n,
            dust: self.sum.dust / n,
            shade: self.sum.shade / n,
            wiring: self.sum.wiring / n,
            unexplained: self.sum.unexplained / n,
        }
    }
}

/// Energy in kWh from readings sampled at irregular times: trapezoids, with
/// gaps over `max_gap_s` treated as no data (the dock was offline).
pub fn energy_kwh(points: &[(i64, f64)], max_gap_s: i64) -> f64 {
    let mut wh = 0.0;
    for w in points.windows(2) {
        let (t0, p0) = w[0];
        let (t1, p1) = w[1];
        let dt = (t1 - t0).abs();
        if dt > 0 && dt <= max_gap_s {
            wh += (p0 + p1) / 2.0 * dt as f64 / 3600.0;
        }
    }
    wh / 1000.0
}

#[cfg(test)]
mod tests {
    use super::*;

    fn r(vd: Verdict, p: f32, pe: f32) -> Reading {
        Reading {
            t: 1,
            p: Some(p),
            pe: Some(pe),
            gc: Some(800.0),
            gcs: Some(1000.0),
            vd,
            ..Default::default()
        }
    }

    #[test]
    fn dust_gap_goes_to_dust() {
        let s = split(&r(Verdict::Dust, 90.0, 100.0));
        assert_eq!(s.dust, 10.0);
        assert_eq!(s.unexplained, 0.0);
        assert_eq!(s.p_clear, 125.0);
    }

    #[test]
    fn small_gap_on_healthy_is_noise() {
        assert_eq!(split(&r(Verdict::Healthy, 98.0, 100.0)).unexplained, 0.0);
        assert_eq!(split(&r(Verdict::Healthy, 90.0, 100.0)).unexplained, 10.0);
    }

    #[test]
    fn dark_has_no_clear_sky() {
        let mut x = r(Verdict::LowLight, 0.0, 0.0);
        x.gc = Some(5.0);
        assert_eq!(split(&x).p_clear, 0.0);
    }

    #[test]
    fn agg_mean() {
        let mut a = Agg::default();
        a.add(&r(Verdict::Dust, 90.0, 100.0));
        a.add(&r(Verdict::Healthy, 100.0, 100.0));
        let m = a.mean();
        assert_eq!(m.dust, 5.0);
        assert_eq!(m.p, 95.0);
    }

    #[test]
    fn energy_skips_gaps() {
        // 1 kW for an hour, then a 2-hour hole.
        let pts = [(0, 1000.0), (3600, 1000.0), (3600 + 7200, 1000.0)];
        assert!((energy_kwh(&pts, 600 * 6) - 1.0).abs() < 1e-9);
    }
}
