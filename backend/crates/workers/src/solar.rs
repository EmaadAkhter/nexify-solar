//! Sun position, clear-sky irradiance on a tilted panel and an explicit I–V
//! model. Same maths as `firmware/dock/lib/nexify_core/solar.cpp` and
//! `web/src/lib/solar.ts`; the simulator uses it to make believable docks.

const DEG: f64 = std::f64::consts::PI / 180.0;

#[derive(Debug, Clone, Copy)]
pub struct SunPos {
    pub elevation: f64,
    pub azimuth: f64,
}

/// Sun elevation and azimuth (degrees) at unix time `t` seconds.
pub fn sun_position(t: f64, lat: f64, lon: f64) -> SunPos {
    let jd = t / 86400.0 + 2440587.5;
    let n = jd - 2451545.0;
    let l = (280.46 + 0.9856474 * n) % 360.0;
    let g = ((357.528 + 0.9856003 * n) % 360.0) * DEG;
    let lambda = (l + 1.915 * g.sin() + 0.02 * (2.0 * g).sin()) * DEG;
    let eps = (23.439 - 0.0000004 * n) * DEG;
    let ra = (eps.cos() * lambda.sin()).atan2(lambda.cos());
    let dec = (eps.sin() * lambda.sin()).asin();
    let gmst = (18.697374558 + 24.06570982441908 * n) % 24.0;
    let ha = gmst * 15.0 * DEG + lon * DEG - ra;
    let phi = lat * DEG;
    let el = (phi.sin() * dec.sin() + phi.cos() * dec.cos() * ha.cos()).asin();
    let mut az = (-ha.sin()).atan2(dec.tan() * phi.cos() - phi.sin() * ha.cos()) / DEG;
    if az < 0.0 {
        az += 360.0;
    }
    SunPos {
        elevation: el / DEG,
        azimuth: az,
    }
}

/// Clear-sky plane-of-array irradiance (W/m²), panel tilted `tilt`° facing `panel_az`°.
pub fn clear_sky_poa(t: f64, lat: f64, lon: f64, tilt: f64, panel_az: f64) -> f64 {
    let sp = sun_position(t, lat, lon);
    if sp.elevation <= 0.5 {
        return 0.0;
    }
    let zen = (90.0 - sp.elevation) * DEG;
    let am = 1.0 / (zen.cos() + 0.50572 * (96.07995 - zen / DEG).powf(-1.6364));
    let dni = 1353.0 * 0.7f64.powf(am.powf(0.678));
    let dhi = 0.1 * dni * zen.cos();
    let ghi = dni * zen.cos() + dhi;
    let b = tilt * DEG;
    let cos_aoi = zen.cos() * b.cos() + zen.sin() * b.sin() * ((sp.azimuth - panel_az) * DEG).cos();
    cos_aoi.max(0.0) * dni + dhi * (1.0 + b.cos()) / 2.0 + ghi * 0.2 * (1.0 - b.cos()) / 2.0
}

#[derive(Debug, Clone, Copy)]
pub struct Module {
    pub isc: f64,
    pub voc: f64,
    pub imp: f64,
    pub vmp: f64,
}

/// 540 Wp module on the sensor head.
pub const MODULE: Module = Module {
    isc: 13.9,
    voc: 49.5,
    imp: 13.0,
    vmp: 41.6,
};

#[derive(Debug, Clone, Copy)]
pub struct IvOpts {
    pub g: f64,
    pub t_cell: f64,
    pub points: usize,
    pub shade_fraction: f64,
    pub shade_level: f64,
    pub extra_rs: f64,
}

/// Explicit I–V model from Isc, Voc, Imp, Vmp (the firmware's PvModel).
/// Returns (v, i) from 0 V up to Voc, as the dock's capacitor sweep sees it.
pub fn iv_curve(m: Module, o: IvOpts) -> (Vec<f64>, Vec<f64>) {
    let (t, g, n) = (o.t_cell, o.g, o.points.max(2));
    let isc_g = m.isc * (g / 1000.0) * (1.0 + 0.0005 * (t - 25.0));
    let voc_g = (m.voc * (1.0 - 0.0032 * (t - 25.0))
        + 36.0 * 1.3 * 8.617e-5 * (t + 273.15) * (g.max(1.0) / 1000.0).ln() * (m.voc / 22.5))
        .max(0.1);
    let ri = m.imp / m.isc;
    let rv = m.vmp / m.voc;
    let c2 = (rv - 1.0) / (1.0 - ri).ln();
    let c1 = (1.0 - ri) * (-rv / c2).exp();
    let cur = |v: f64, scale: f64, vo: f64| {
        (isc_g * scale * (1.0 - c1 * ((v / (c2 * vo)).exp() - 1.0))).max(0.0)
    };
    // Voltage of a substring carrying current i.
    let v_at = |i: f64, scale: f64, vo: f64| {
        if i >= isc_g * scale {
            return -0.6 * (vo / 22.5);
        }
        let (mut lo, mut hi) = (0.0, vo);
        for _ in 0..40 {
            let mid = (lo + hi) / 2.0;
            if cur(mid, scale, vo) > i {
                lo = mid
            } else {
                hi = mid
            }
        }
        (lo + hi) / 2.0
    };
    let (sf, sl, rs) = (o.shade_fraction, o.shade_level, o.extra_rs);
    let (mut vs, mut is) = (vec![], vec![]);
    for k in (0..n).rev() {
        let i = isc_g * k as f64 / n as f64;
        let mut v = if sf > 0.0 {
            v_at(i, 1.0, voc_g * (1.0 - sf)) + v_at(i, sl, voc_g * sf)
        } else {
            v_at(i, 1.0, voc_g)
        };
        v -= i * rs;
        if v < 0.0 {
            continue;
        }
        vs.push(v);
        is.push(i);
    }
    if !vs.is_empty() && vs[0] > 0.02 * voc_g {
        vs.insert(0, 0.0);
        is.insert(0, is[0]);
    }
    (vs, is)
}

#[derive(Debug, Clone, Copy, Default)]
pub struct IvSummary {
    pub pmax: f64,
    pub vmp: f64,
    pub imp: f64,
    pub voc: f64,
    pub isc: f64,
    pub ff: f64,
}

pub fn summarise_iv(v: &[f64], i: &[f64]) -> IvSummary {
    let mut s = IvSummary::default();
    for (&vk, &ik) in v.iter().zip(i) {
        if vk * ik > s.pmax {
            s.pmax = vk * ik;
            s.vmp = vk;
            s.imp = ik;
        }
        s.voc = s.voc.max(vk);
    }
    s.isc = i.first().copied().unwrap_or(0.0);
    if s.voc > 0.0 && s.isc > 0.0 {
        s.ff = s.pmax / (s.voc * s.isc);
    }
    s
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn noon_in_pune_is_high() {
        // 2025-12-09 06:45 UTC = 12:15 IST.
        let sp = sun_position(1_765_262_700.0, 18.52, 73.86);
        assert!(sp.elevation > 45.0 && sp.elevation < 55.0, "{sp:?}");
        let g = clear_sky_poa(1_765_262_700.0, 18.52, 73.86, 18.0, 180.0);
        assert!(g > 800.0 && g < 1100.0, "{g}");
        // Midnight IST: dark.
        assert_eq!(
            clear_sky_poa(1_765_218_600.0, 18.52, 73.86, 18.0, 180.0),
            0.0
        );
    }

    #[test]
    fn iv_matches_module_at_stc() {
        let o = IvOpts {
            g: 1000.0,
            t_cell: 25.0,
            points: 200,
            shade_fraction: 0.0,
            shade_level: 1.0,
            extra_rs: 0.0,
        };
        let (v, i) = iv_curve(MODULE, o);
        let s = summarise_iv(&v, &i);
        assert!((s.pmax - 540.0).abs() < 15.0, "{s:?}");
        assert!(s.ff > 0.7 && s.ff < 0.85);
        // Shade adds a step and costs power.
        let (v2, i2) = iv_curve(
            MODULE,
            IvOpts {
                shade_fraction: 1.0 / 3.0,
                shade_level: 0.4,
                ..o
            },
        );
        assert!(summarise_iv(&v2, &i2).pmax < s.pmax * 0.9);
    }
}
