// Sun position and clear-sky irradiance on a tilted panel.
// Same maths as firmware/dock/lib/nexify_core/solar.cpp.

const DEG = Math.PI / 180;

export function sunPosition(tMs: number, lat: number, lon: number) {
  const jd = tMs / 86400000 + 2440587.5;
  const n = jd - 2451545.0;
  const L = (280.46 + 0.9856474 * n) % 360;
  const g = ((357.528 + 0.9856003 * n) % 360) * DEG;
  const lambda = (L + 1.915 * Math.sin(g) + 0.02 * Math.sin(2 * g)) * DEG;
  const eps = (23.439 - 0.0000004 * n) * DEG;
  const ra = Math.atan2(Math.cos(eps) * Math.sin(lambda), Math.cos(lambda));
  const dec = Math.asin(Math.sin(eps) * Math.sin(lambda));
  const gmst = (18.697374558 + 24.06570982441908 * n) % 24;
  const ha = gmst * 15 * DEG + lon * DEG - ra;
  const phi = lat * DEG;
  const el = Math.asin(Math.sin(phi) * Math.sin(dec) + Math.cos(phi) * Math.cos(dec) * Math.cos(ha));
  let az = Math.atan2(-Math.sin(ha), Math.tan(dec) * Math.cos(phi) - Math.sin(phi) * Math.cos(ha)) / DEG;
  if (az < 0) az += 360;
  return { elevation: el / DEG, azimuth: az };
}

export function clearSkyPoa(tMs: number, lat: number, lon: number, tilt = 18, panelAz = 180) {
  const sp = sunPosition(tMs, lat, lon);
  if (sp.elevation <= 0.5) return 0;
  const zen = (90 - sp.elevation) * DEG;
  const am = 1 / (Math.cos(zen) + 0.50572 * Math.pow(96.07995 - zen / DEG, -1.6364));
  const dni = 1353 * Math.pow(0.7, Math.pow(am, 0.678));
  const dhi = 0.1 * dni * Math.cos(zen);
  const ghi = dni * Math.cos(zen) + dhi;
  const b = tilt * DEG;
  const cosAoi = Math.cos(zen) * Math.cos(b) + Math.sin(zen) * Math.sin(b) * Math.cos((sp.azimuth - panelAz) * DEG);
  return Math.max(0, cosAoi) * dni + dhi * (1 + Math.cos(b)) / 2 + ghi * 0.2 * (1 - Math.cos(b)) / 2;
}

/** Explicit I–V model from Isc, Voc, Imp, Vmp (same as the firmware's PvModel). */
export function ivCurve(opts: {
  isc: number; voc: number; imp: number; vmp: number;
  g: number; tCell?: number; points?: number; shadeFraction?: number; shadeLevel?: number; extraRs?: number;
}) {
  const { isc, voc, imp, vmp, g } = opts;
  const t = opts.tCell ?? 40;
  const n = opts.points ?? 120;
  const iscG = isc * (g / 1000) * (1 + 0.0005 * (t - 25));
  const vocG = Math.max(0.1, voc * (1 - 0.0032 * (t - 25)) + 36 * 1.3 * 8.617e-5 * (t + 273.15) * Math.log(Math.max(g, 1) / 1000) * (voc / 22.5));
  const ri = imp / isc, rv = vmp / voc;
  const c2 = (rv - 1) / Math.log(1 - ri);
  const c1 = (1 - ri) * Math.exp(-rv / c2);
  const cur = (v: number, scale = 1, vo = vocG) => Math.max(0, iscG * scale * (1 - c1 * (Math.exp(v / (c2 * vo)) - 1)));
  // Invert: voltage of a substring carrying current i
  const vAt = (i: number, scale: number, vo: number) => {
    if (i >= iscG * scale) return -0.6 * (vo / 22.5);
    let lo = 0, hi = vo;
    for (let k = 0; k < 40; k++) { const m = (lo + hi) / 2; if (cur(m, scale, vo) > i) lo = m; else hi = m; }
    return (lo + hi) / 2;
  };
  const sf = opts.shadeFraction ?? 0, sl = opts.shadeLevel ?? 1, rs = opts.extraRs ?? 0;
  const V: number[] = [], I: number[] = [];
  for (let k = n - 1; k >= 0; k--) {
    const i = (iscG * k) / n;
    let v: number;
    if (sf > 0) v = vAt(i, 1, vocG * (1 - sf)) + vAt(i, sl, vocG * sf);
    else v = vAt(i, 1, vocG);
    v -= i * rs;
    if (v < 0) continue;   // the capacitor starts at 0 V: points below it are never seen
    V.push(v); I.push(i);
  }
  // A real sweep starts at 0 V: extend the curve flat to the axis if series resistance cut it short.
  if (V.length && V[0] > 0.02 * vocG) { V.unshift(0); I.unshift(I[0]); }
  return { v: V, i: I };
}

export function summariseIv(v: number[], i: number[]) {
  let pmax = 0, vmp = 0, imp = 0, voc = 0;
  for (let k = 0; k < v.length; k++) {
    if (v[k] * i[k] > pmax) { pmax = v[k] * i[k]; vmp = v[k]; imp = i[k]; }
    voc = Math.max(voc, v[k]);
  }
  const isc = i[0] ?? 0;
  return { pmax, vmp, imp, voc, isc, ff: voc && isc ? pmax / (voc * isc) : 0 };
}
