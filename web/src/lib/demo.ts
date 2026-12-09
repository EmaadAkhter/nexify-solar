// Demo fleet simulator. Every number it makes is SIMULATED, and the
// dashboard says so wherever demo data is shown. It exists so the dashboard can
// be shown without the rooftop rig, and it follows the same physics and rules
// as the firmware: soiling at 0.37 %/day (IIT Gandhinagar), clouds lower the
// expected power too (so they are weather, not a fault), shade comes back at
// the same hour each day, and a wiring fault is a sudden step.

import { clearSkyPoa, ivCurve, summariseIv } from "./solar";
import type {
  Action, CaseFile, Cause, Reading, RiverBucket, RobotState, SiteDetail, SiteSummary,
  SunClockCell, Sweep, Verdict, Witness,
} from "./types";

type Scenario = "dust" | "dust_light" | "wiring" | "shade" | "cloudy" | "healthy" | "recovered" | "uncertain" | "cleaning";

interface DemoSite {
  id: string; name: string; city: string; lat: number; lon: number;
  kw: number; scenario: Scenario; daysSinceClean: number; cloudiness: number;
}

export const DEMO_SITES: DemoSite[] = [
  { id: "aarohi-residency", name: "Aarohi Residency, Wing B", city: "Pune", lat: 18.52, lon: 73.86, kw: 8, scenario: "dust", daysSinceClean: 19, cloudiness: 0.1 },
  { id: "vidarbha-cold-store", name: "Vidarbha Cold Store", city: "Nagpur", lat: 21.15, lon: 79.09, kw: 10, scenario: "wiring", daysSinceClean: 6, cloudiness: 0.05 },
  { id: "kothari-house", name: "Kothari house", city: "Ahmedabad", lat: 23.02, lon: 72.57, kw: 5, scenario: "shade", daysSinceClean: 4, cloudiness: 0.05 },
  { id: "indus-warehouse", name: "Indus Logistics warehouse", city: "Indore", lat: 22.72, lon: 75.86, kw: 10, scenario: "cleaning", daysSinceClean: 31, cloudiness: 0.1 },
  { id: "greenfield-school", name: "Greenfield Public School", city: "Jaipur", lat: 26.91, lon: 75.79, kw: 10, scenario: "cloudy", daysSinceClean: 7, cloudiness: 0.55 },
  { id: "sai-clinic", name: "Sai Clinic", city: "Hyderabad", lat: 17.39, lon: 78.49, kw: 3, scenario: "recovered", daysSinceClean: 1, cloudiness: 0.1 },
  { id: "bandra-bakery", name: "Bandra Bakehouse", city: "Mumbai", lat: 19.06, lon: 72.84, kw: 4, scenario: "uncertain", daysSinceClean: 9, cloudiness: 0.2 },
  { id: "patil-farmhouse", name: "Patil farmhouse", city: "Nashik", lat: 20.0, lon: 73.79, kw: 6, scenario: "dust_light", daysSinceClean: 9, cloudiness: 0.1 },
  { id: "seaview-hostel", name: "Seaview Girls' Hostel", city: "Visakhapatnam", lat: 17.69, lon: 83.22, kw: 9, scenario: "healthy", daysSinceClean: 3, cloudiness: 0.15 },
  { id: "backwater-homestay", name: "Backwater Homestay", city: "Kochi", lat: 9.93, lon: 76.27, kw: 3, scenario: "cloudy", daysSinceClean: 5, cloudiness: 0.75 },
];

const IST = 5.5 * 3600 * 1000;
const SOIL_PER_DAY = 0.0037;
const MODULE = { isc: 13.9, voc: 49.5, imp: 13.0, vmp: 41.6 };   // 540 Wp module on the sensor head

function hash(s: string) { let h = 2166136261; for (const c of s) { h ^= c.charCodeAt(0); h = Math.imul(h, 16777619); } return h >>> 0; }
function rng(seed: number) {
  return () => { seed |= 0; seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}

/** Midnight IST (as UTC ms) of the day being shown. Before 09:00 IST we show yesterday in full. */
export function demoDay(now: number) {
  const ist = now + IST;
  const hour = new Date(ist).getUTCHours();
  const dayStartIst = Math.floor(ist / 86400000) * 86400000;
  const showYesterday = hour < 9;
  const start = (showYesterday ? dayStartIst - 86400000 : dayStartIst) - IST;
  const end = showYesterday ? start + 86400000 : now;
  return { start, end, label: showYesterday ? "Yesterday" : "Today" };
}

function clouds(r: () => number, cloudiness: number) {
  const ph = [r() * 6.28, r() * 6.28, r() * 6.28];
  const fr = [0.9 + r(), 2.3 + r() * 2, 5 + r() * 4];
  return (hourFrac: number) => {
    if (cloudiness <= 0) return 1;
    let s = 0;
    for (let k = 0; k < 3; k++) s += Math.sin(hourFrac * fr[k] + ph[k]) / (k + 1);
    const c = Math.max(0, Math.min(1, 0.5 + s * 0.55));            // 0 clear … 1 overcast
    return 1 - cloudiness * Math.pow(c, 1.5) * 0.9;
  };
}

interface Losses { dust: number; shade: number; wiring: number; unexplained: number }

function lossesAt(site: DemoSite, hour: number, dayOffset: number, stepAt: number): Losses {
  // dayOffset 0 = the day shown, −1 = the day before…
  const l: Losses = { dust: 0, shade: 0, wiring: 0, unexplained: 0 };
  let since = site.daysSinceClean + dayOffset;
  if (site.scenario === "recovered" && dayOffset < 0) since = 18 + dayOffset + 1;   // cleaned yesterday evening
  if (site.scenario === "cleaning" && dayOffset < 0) since = site.daysSinceClean + dayOffset;
  if (since >= 0) l.dust = SOIL_PER_DAY * since;
  if (site.scenario === "shade" && dayOffset >= -5 && hour >= 15 && hour < 16.5) {
    l.shade = 0.32 * Math.sin(((hour - 15) / 1.5) * Math.PI) ** 0.6;
  }
  if (site.scenario === "wiring" && dayOffset === 0 && hour >= stepAt) l.wiring = 0.34;
  if (site.scenario === "uncertain") l.unexplained = 0.07;
  return l;
}

function verdictFor(s: Scenario): { verdict: Verdict; confidence: number; action: Action; reason: string; robot: RobotState } {
  switch (s) {
    case "dust": return { verdict: "dust", confidence: 90, action: "clean_scheduled", robot: "docked",
      reason: "Sunlight is normal on two sources; the twin cell and the dust sensor both see dust." };
    case "cleaning": return { verdict: "dust", confidence: 90, action: "cleaning", robot: "mist_out",
      reason: "Dust confirmed by two layers. The dry pass left some behind, so the robot is misting." };
    case "wiring": return { verdict: "wiring", confidence: 80, action: "call_installer", robot: "docked",
      reason: "Output dropped by a third in one step at 11:20 while sunlight stayed steady. No dust on any layer." };
    case "shade": return { verdict: "shade", confidence: 80, action: "check_shade", robot: "docked",
      reason: "Output falls between 15:00 and 16:30 every day for six days, and the I–V curve has a bypass-diode step." };
    case "cloudy": return { verdict: "cloud", confidence: 85, action: "none", robot: "docked",
      reason: "Output follows the sunlight down. The clean cell and the sky data both say it is cloud." };
    case "recovered": return { verdict: "healthy", confidence: 90, action: "none", robot: "docked",
      reason: "Output is back within 1% of expected after yesterday's clean. Logged as a dust case." };
    case "uncertain": return { verdict: "uncertain", confidence: 35, action: "none", robot: "docked",
      reason: "Output is 7% low, but the sky data and the clean cell disagree about the sunlight. Logging only." };
    case "dust_light": return { verdict: "healthy", confidence: 85, action: "none", robot: "docked",
      reason: "A little dust (about 3%). Below the 5% line where a clean pays for itself." };
    default: return { verdict: "healthy", confidence: 90, action: "none", robot: "docked",
      reason: "Output matches what the sunlight should give." };
  }
}

function makeSweep(site: DemoSite, g: number, t: number, losses: Losses, clean: boolean): Sweep {
  const tc = 25 + g * 0.03;
  const scale = clean ? 1 : (1 - losses.dust);
  const shaded = !clean && site.scenario === "shade";
  const curve = ivCurve({
    isc: MODULE.isc * scale, voc: MODULE.voc, imp: MODULE.imp * scale, vmp: MODULE.vmp, g, tCell: tc, points: 140,
    shadeFraction: shaded ? 1 / 3 : 0, shadeLevel: 0.4, extraRs: !clean && site.scenario === "wiring" ? 0.35 : 0,
  });
  const s = summariseIv(curve.v, curve.i);
  const ref = summariseIv(ivCurve({ ...MODULE, g, tCell: tc, points: 140 }).v, ivCurve({ ...MODULE, g, tCell: tc, points: 140 }).i);
  return {
    t, g, voc: s.voc, isc: s.isc, pmax: s.pmax, vmp: s.vmp, imp: s.imp, ff: s.ff,
    rs: !clean && site.scenario === "wiring" ? 0.77 : 0.42,
    humps: shaded ? 2 : 1, pexp: ref.pmax, v: curve.v, i: curve.i,
  };
}

function simulate(site: DemoSite, now: number, tariff: number): SiteDetail {
  const { start, end } = demoDay(now);
  const dayIdx = Math.floor((start + IST) / 86400000);
  const r = rng(hash(site.id + dayIdx));
  const cloud = clouds(r, site.cloudiness);
  const stepAt = 11 + 20 / 60;
  const v = verdictFor(site.scenario);
  const watts = site.kw * 1000 * 0.86;     // rated × system losses (inverter, wiring, temperature)

  const readings: Reading[] = [];
  const river: RiverBucket[] = [];
  const totals = { actual: 0, wiring: 0, shade: 0, dust: 0, unexplained: 0, cloud: 0 };
  const stepMs = 5 * 60000;
  let bucket: RiverBucket | null = null; let bucketN = 0;

  for (let t = start + 5.5 * 3600000; t <= Math.min(end, start + 19.5 * 3600000); t += stepMs) {
    const hour = ((t + IST) % 86400000) / 3600000;
    const gcs = clearSkyPoa(t, site.lat, site.lon, 18, 180);
    const gc = gcs * cloud(hour);
    const tc = 25 + gc * 0.03;
    const temp = 1 - 0.004 * (tc - 25);
    const pe = (watts * gc) / 1000 * temp;
    const pClear = (watts * gcs) / 1000 * (1 - 0.004 * (gcs * 0.03));
    const L = lossesAt(site, hour, 0, stepAt);
    const noise = 1 + (r() - 0.5) * 0.012;
    const afterDust = pe * (1 - L.dust);
    const afterShade = afterDust * (1 - L.shade);
    const afterWire = afterShade * (1 - L.wiring);
    const p = Math.max(0, afterWire * (1 - L.unexplained) * noise);
    const parts = {
      dust: pe - afterDust, shade: afterDust - afterShade, wiring: afterShade - afterWire,
      unexplained: Math.max(0, afterWire - p), cloud: Math.max(0, pClear - pe),
    };
    const pr = gc > 300 ? p / pe : null;
    const skyBias = site.scenario === "uncertain" ? 1.32 : 1;
    readings.push({
      t, p, pe, pClear, pr, gc, gt: gc * (1 - L.dust * 1.05), gs: gc * skyBias * (1 + (r() - 0.5) * 0.08), gcs,
      sr: gc > 150 ? 1 - L.dust * 1.05 : null, di: L.dust * 560 + (r() - 0.5) * 2, tp: tc - 2,
      vd: gc < 300 ? "low_light" : v.verdict,
    });
    const h = stepMs / 3600000 / 1000;   // W·step → kWh
    totals.actual += p * h; totals.dust += parts.dust * h; totals.shade += parts.shade * h;
    totals.wiring += parts.wiring * h; totals.unexplained += parts.unexplained * h; totals.cloud += parts.cloud * h;

    if (!bucket || t - bucket.t >= 15 * 60000) {
      if (bucket) { for (const k of ["actual", "wiring", "shade", "dust", "unexplained", "cloud"] as const) bucket[k] /= bucketN; river.push(bucket); }
      bucket = { t, actual: 0, wiring: 0, shade: 0, dust: 0, unexplained: 0, cloud: 0 }; bucketN = 0;
    }
    bucket.actual += p; bucket.dust += parts.dust; bucket.shade += parts.shade; bucket.wiring += parts.wiring;
    bucket.unexplained += parts.unexplained; bucket.cloud += parts.cloud; bucketN++;
  }
  if (bucket && bucketN) { for (const k of ["actual", "wiring", "shade", "dust", "unexplained", "cloud"] as const) bucket[k] /= bucketN; river.push(bucket); }

  // Sun clock: 14 days × daylight hours, % loss against expected (weather excluded).
  const sunClock: SunClockCell[] = [];
  for (let d = -13; d <= 0; d++) {
    for (let hr = 6; hr <= 18; hr++) {
      if (d === 0 && start + (hr + 1) * 3600000 > end) { sunClock.push({ day: d, hour: hr, loss: null }); continue; }
      const L = lossesAt(site, hr + 0.5, d, stepAt);
      const tot = 1 - (1 - L.dust) * (1 - L.shade) * (1 - L.wiring) * (1 - L.unexplained);
      const rr = rng(hash(site.id + d + "x" + hr))();
      sunClock.push({ day: d, hour: hr, loss: Math.max(0, tot * 100 + (rr - 0.5) * 1.2) });
    }
  }

  const last = [...readings].reverse().find((x) => x.gc > 300) ?? readings[readings.length - 1];
  const Lnow = lossesAt(site, 12.5, 0, stepAt);
  const lossNow = site.scenario === "wiring" ? 34 :
    (1 - (1 - Lnow.dust) * (1 - Lnow.shade) * (1 - Lnow.wiring) * (1 - Lnow.unexplained)) * 100;
  const sweepT = last ? last.t : start + 12 * 3600000;
  const gS = last ? Math.max(500, last.gc) : 850;
  const sweep = makeSweep(site, gS, sweepT, lossesAt(site, 15.5, 0, stepAt), false);
  // 14 days of afternoon sweeps for the I–V history surface.
  const ivHistory = Array.from({ length: 14 }, (_, k) => {
    const off = k - 13;
    const l = lossesAt(site, 15.5, off, off === 0 ? stepAt : 99);
    const sw = makeSweep({ ...site, scenario: off < -5 && site.scenario === "shade" ? "healthy" : off < 0 && site.scenario === "wiring" ? "healthy" : site.scenario },
      900, start + off * 86400000 + 10 * 3600000, l, false);
    return { t: sw.t, g: sw.g, v: sw.v, i: sw.i, pmax: sw.pmax, ff: sw.ff };
  });
  const baseline = makeSweep(site, gS, sweepT - 86400000 * 10, Lnow, true);

  const dailyKwh = site.kw * 4.6;
  const faultFrac = site.scenario === "shade" ? 0.32 * 1.5 / 6.5 * 0.6 :
    site.scenario === "uncertain" || site.scenario === "dust_light" || site.scenario === "healthy" || site.scenario === "cloudy" ? 0 :
    site.scenario === "recovered" ? 0 : lossNow / 100;
  const inrLostPerDay = dailyKwh * faultFrac * tariff;

  const fmtW = (x: number) => `${Math.round(x)} W/m²`;
  const dustSeen = Lnow.dust > 0.03;
  const witnesses: Witness[] = [
    { layer: "clean", name: "Clean reference cell", value: fmtW(last?.gc ?? 0),
      says: (last?.gc ?? 0) > 300 ? "Sunlight is normal for this hour." : "It is too dark to judge.",
      stance: v.verdict === "cloud" ? "neutral" : "supports" },
    { layer: "twin", name: "Twin cell", value: last?.sr != null ? `${Math.round(last.sr * 100)}% of clean` : "—",
      says: dustSeen ? "Sees less light than the clean cell: dust on the glass." : "Reads the same as the clean cell: no dust film.",
      stance: v.verdict === "dust" ? (dustSeen ? "supports" : "disagrees") : dustSeen ? "disagrees" : "supports" },
    { layer: "dust", name: "Optical dust sensor", value: last?.di != null ? `${last.di >= 0 ? "+" : ""}${Math.round(last.di)}%` : "—",
      says: dustSeen ? "IR scatter is up: there is dust on the coupon." : "Glass is clean.",
      stance: v.verdict === "dust" ? (dustSeen ? "supports" : "disagrees") : dustSeen ? "disagrees" : "supports" },
    { layer: "sky", name: "Sky data", value: last?.gs != null ? fmtW(last.gs) : "offline",
      says: site.scenario === "uncertain" ? "Says it should be 30% brighter. Disagrees with the clean cell." :
        site.scenario === "cloudy" ? "Cloud cover over the site. Agrees: less sunlight." : "Agrees with the clean cell.",
      stance: site.scenario === "uncertain" ? "disagrees" : "supports" },
  ];

  const at = (h: number, d = 0) => start + d * 86400000 + h * 3600000;
  const cases: CaseFile[] = [];
  if (site.scenario === "dust" || site.scenario === "cleaning")
    cases.push({ id: site.id + "-c1", opened: at(10.8), cause: "dust", title: "Dust building up",
      outcome: "open", steps: [
        { t: at(10.8), text: `Output ${lossNow.toFixed(1)}% below what the sunlight should give.` },
        { t: at(10.82), text: "Clean cell and sky data agree: sunlight is normal." },
        { t: at(11), text: "Twin cell and dust sensor both see dust. Verdict: dust, 90% sure." },
        site.scenario === "cleaning"
          ? { t: at(17.9), text: "Dusk window open. Dry pass done; dust stuck, misting now." }
          : { t: at(18.1), text: "Robot will clean in the dusk window." },
      ], waterL: site.scenario === "cleaning" ? 0.7 : undefined });
  if (site.scenario === "wiring")
    cases.push({ id: site.id + "-w1", opened: at(stepAt), cause: "wiring", title: "Sudden drop at 11:20", outcome: "open",
      steps: [
        { t: at(stepAt), text: "Output fell 34% in one step. Sunlight steady (±2%)." },
        { t: at(stepAt + 0.006), text: "Confirmed on the next reading. Skipped the 10-minute filter." },
        { t: at(stepAt + 0.25), text: "I–V sweep: series resistance up from 0.42 to 0.77 Ω. No shading step, no dust." },
        { t: at(stepAt + 0.26), text: "Technician request raised: check MC4 connectors on string 2." },
      ] });
  if (site.scenario === "shade")
    cases.push({ id: site.id + "-s1", opened: at(15.2, -5), cause: "shade", title: "Afternoon shadow, six days running",
      outcome: "open", steps: [
        { t: at(15.2, -5), text: "First dip between 15:00 and 16:30. Dust layers clean." },
        { t: at(15.5, -3), text: "Same hour three days in a row: not a cloud." },
        { t: at(15.5), text: "I–V curve shows a bypass-diode step: a third of the module is shaded." },
      ] });
  if (site.scenario === "recovered" || site.scenario === "dust_light" || site.scenario === "healthy")
    cases.push({ id: site.id + "-r1", opened: at(10.5, -1), cause: "dust", title: "Dust cleaned, output back",
      outcome: "resolved", kwhRecoveredPerDay: +(site.kw * 4.6 * 0.066).toFixed(2), waterL: 0.6, steps: [
        { t: at(10.5, -1), text: "Output 6.6% low. Twin cell and dust sensor agreed: dust." },
        { t: at(18.0, -1), text: "Robot cleaned at dusk: dry pass, then mist. 0.6 L of water." },
        { t: at(10.2), text: "Next morning: output within 1% of expected. Dust confirmed." },
      ] });
  if (site.scenario === "uncertain")
    cases.push({ id: site.id + "-u1", opened: at(11), cause: "uncertain", title: "Low output, sources disagree",
      outcome: "open", steps: [
        { t: at(11), text: "Output 7% low for over 10 minutes." },
        { t: at(11.2), text: "Sky data says 30% more sunlight than the clean cell. Only one source says normal." },
        { t: at(11.25), text: "No cleaning on one sensor's word. Logging until sources agree." },
      ] });
  // An older resolved case where cleaning did NOT help: shows the self-check.
  if (site.scenario === "shade")
    cases.push({ id: site.id + "-x", opened: at(14, -9), cause: "dust", title: "Cleaning didn't help, so not dust",
      outcome: "revised", waterL: 0.5, steps: [
        { t: at(14, -9), text: "Light dust and a 4% dip; robot cleaned at dusk." },
        { t: at(11, -8), text: "Output did not come back. Verdict revised: cause was not dust." },
      ] });

  const kwhLost = totals.dust + totals.shade + totals.wiring + totals.unexplained;
  return {
    id: site.id, name: site.name, city: site.city, systemKw: site.kw, installer: "", live: false,
    lastSeen: end, ...v,
    pr: last?.pr ?? null, lossPct: site.scenario === "shade" ? faultFrac * 100 : Math.max(0, lossNow),
    kwhToday: totals.actual, kwhLostToday: kwhLost, inrLostPerDay,
    nextCleanAt: v.action === "clean_scheduled" ? at(18.1) : null,
    unit: "kW", readings, river,
    riverTotalsKwh: totals as Record<Cause | "actual" | "unexplained", number>,
    sweep, baseline, sunClock, witnesses, cases, ivHistory,
    robotProgress: site.scenario === "cleaning" ? 64 : 0, tariff,
  };
}

export function demoFleet(now: number, tariff: number): SiteSummary[] {
  return DEMO_SITES.map((s) => {
    const d = simulate(s, now, tariff);
    const { readings, river, riverTotalsKwh, sweep, baseline, sunClock, witnesses, cases, unit, robotProgress, tariff: _t, ivHistory: _h, ...summary } = d;
    void readings; void river; void riverTotalsKwh; void sweep; void baseline; void sunClock; void witnesses; void cases; void unit; void robotProgress; void _t; void _h;
    return summary;
  });
}

export function demoSite(id: string, now: number, tariff: number): SiteDetail | null {
  const s = DEMO_SITES.find((x) => x.id === id);
  return s ? simulate(s, now, tariff) : null;
}
