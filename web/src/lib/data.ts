// Where the dashboard's data comes from. Server-only.
//
// * Rust API (NEXIFY_API_URL): every site, real and simulated, comes from it.
// * Without it: demo sites simulated in lib/demo.ts, marked live: false.
// * Live sites: from Supabase when SUPABASE_URL and SUPABASE_SERVICE_ROLE_KEY are
//   set. The browser never sees the key; pages and /api routes call this file.
import "server-only";
import { createClient, type SupabaseClient } from "@supabase/supabase-js";
import { demoDay, demoFleet, demoSite } from "./demo";
import { ApiError, apiConfigured, apiGet, type Caller } from "./api";
import { needsAttention } from "./verdicts";
import type {
  Action, CaseFile, Cause, Reading, RiverBucket, RobotState, SiteDetail, SiteSummary,
  SunClockCell, Sweep, Verdict, Witness,
} from "./types";

export const TARIFF = Number(process.env.NEXT_PUBLIC_TARIFF_INR || 7);
const IST = 5.5 * 3600 * 1000;

let client: SupabaseClient | null | undefined;
export function db(): SupabaseClient | null {
  if (client !== undefined) return client;
  const url = process.env.SUPABASE_URL, key = process.env.SUPABASE_SERVICE_ROLE_KEY;
  client = url && key ? createClient(url, key, { auth: { persistSession: false } }) : null;
  return client;
}

export function liveConfigured() { return apiConfigured() || db() !== null; }

// ---------------------------------------------------------------------------
interface DbSite { id: string; name: string; city: string | null; system_kw: number | null; installer: string | null; tariff_inr: number | null }
interface DbDevice { id: string; site_id: string; last_seen: string | null; panel_wp: number | null }
interface DbReading {
  t: string; v: number | null; i: number | null; p: number | null; pe: number | null; pr: number | null; lo: number | null;
  gc: number | null; gt: number | null; gs: number | null; gcs: number | null; sr: number | null; di: number | null;
  tp: number | null; vd: Verdict | null; cf: number | null; ac: Action | null; rb: RobotState | null; ly: number | null;
}
interface DbSweep { t: string; g: number; voc: number; isc: number; pmax: number; vmp: number; imp: number; ff: number; rs: number; humps: number; pexp: number; v: number[]; i: number[] }
interface DbEvent { id: number; t: string; type: string; data: Record<string, unknown> | null }

const REASONS: Partial<Record<Verdict, string>> = {
  healthy: "Output matches what the sunlight should give.",
  low_light: "Too little sunlight to judge the panel.",
  cloud: "Sunlight is low and the sky data agrees: cloud. No action.",
  dust: "Sunlight is normal; the twin cell and the dust sensor see dust.",
  shade: "The I–V curve has a step: part of the panel is shaded.",
  wiring: "Output dropped in one step while sunlight stayed steady: wiring or connector fault.",
  ref_fault: "The panel makes more than the clean reference allows: the reference needs a wipe.",
  uncertain: "Sources disagree about the sunlight. Logging, no action.",
  watching: "Output is low. Waiting 10 minutes in case it is a passing cloud.",
};

function toSweep(s: DbSweep | null): Sweep | null {
  if (!s) return null;
  return { ...s, t: Date.parse(s.t), v: s.v ?? [], i: s.i ?? [] };
}

async function liveSummaries(): Promise<SiteSummary[]> {
  const c = db();
  if (!c) return [];
  const { data: sites } = await c.from("sites").select("*");
  const { data: devices } = await c.from("devices").select("id, site_id, last_seen, panel_wp");
  if (!sites || !devices) return [];
  const out: SiteSummary[] = [];
  for (const s of sites as DbSite[]) {
    const dev = (devices as DbDevice[]).find((d) => d.site_id === s.id);
    if (!dev) continue;
    out.push(await summaryFor(c, s, dev));
  }
  return out;
}

async function summaryFor(c: SupabaseClient, s: DbSite, dev: DbDevice): Promise<SiteSummary> {
  const { data: rows } = await c.from("readings").select("*").eq("device_id", dev.id).order("t", { ascending: false }).limit(1);
  const r = (rows?.[0] ?? null) as DbReading | null;
  const { start } = demoDay(Date.now());
  const { data: buckets } = await c.rpc("river_buckets", { dev: dev.id, t0: new Date(start).toISOString(), t1: new Date().toISOString() });
  let kwh = 0, lost = 0;
  for (const b of (buckets ?? []) as { bp: number; bdust: number; bshade: number; bwiring: number; bunexplained: number }[]) {
    kwh += (b.bp ?? 0) * 0.25 / 1000;
    lost += ((b.bdust ?? 0) + (b.bshade ?? 0) + (b.bwiring ?? 0) + (b.bunexplained ?? 0)) * 0.25 / 1000;
  }
  const verdict = (r?.vd ?? "starting") as Verdict;
  const tariff = s.tariff_inr ?? TARIFF;
  const kw = s.system_kw ?? (dev.panel_wp ?? 20) / 1000;
  const lossPct = r?.lo ?? 0;
  return {
    id: s.id, name: s.name, city: s.city ?? "", systemKw: kw, installer: s.installer ?? "", live: true,
    lastSeen: dev.last_seen ? Date.parse(dev.last_seen) : r ? Date.parse(r.t) : null,
    verdict, confidence: r?.cf ?? 0, action: (r?.ac ?? "none") as Action, reason: REASONS[verdict] ?? "",
    pr: r?.pr ?? null, lossPct, kwhToday: kwh, kwhLostToday: lost,
    inrLostPerDay: needsAttention(verdict) ? kw * 4.6 * (lossPct / 100) * tariff : 0,
    robot: (r?.rb ?? "docked") as RobotState, nextCleanAt: null,
  };
}

async function liveDetail(id: string): Promise<SiteDetail | null> {
  const c = db();
  if (!c) return null;
  const { data: site } = await c.from("sites").select("*").eq("id", id).maybeSingle();
  if (!site) return null;
  const { data: dev } = await c.from("devices").select("id, site_id, last_seen, panel_wp").eq("site_id", id).limit(1).maybeSingle();
  if (!dev) return null;
  const summary = await summaryFor(c, site as DbSite, dev as DbDevice);
  const now = Date.now();
  const { start, end } = demoDay(now);

  // Today's readings, thinned to one per minute for the charts.
  const { data: rows } = await c.from("readings")
    .select("t,p,pe,pr,gc,gt,gs,gcs,sr,di,tp,vd")
    .eq("device_id", dev.id).gte("t", new Date(start).toISOString()).lte("t", new Date(end).toISOString())
    .order("t", { ascending: true }).limit(10000);
  const readings: Reading[] = [];
  let lastMin = -1;
  for (const r of (rows ?? []) as DbReading[]) {
    const t = Date.parse(r.t), m = Math.floor(t / 60000);
    if (m === lastMin) continue;
    lastMin = m;
    const pe = r.pe ?? 0, gc = r.gc ?? 0, gcs = r.gcs ?? 0;
    readings.push({ t, p: r.p ?? 0, pe, pClear: gc > 30 ? Math.max(pe, (pe * gcs) / gc) : 0, pr: r.pr, gc, gt: r.gt ?? 0,
      gs: r.gs, gcs, sr: r.sr, di: r.di, tp: r.tp, vd: (r.vd ?? "starting") as Verdict });
  }

  const { data: b } = await c.rpc("river_buckets", { dev: dev.id, t0: new Date(start).toISOString(), t1: new Date(end).toISOString() });
  const river: RiverBucket[] = [];
  const totals: Record<Cause | "actual" | "unexplained", number> = { actual: 0, wiring: 0, shade: 0, dust: 0, unexplained: 0, cloud: 0 };
  for (const x of (b ?? []) as { bt: string; bp: number; bpe: number; bgc: number; bgcs: number; bdust: number; bshade: number; bwiring: number; bunexplained: number }[]) {
    const clear = x.bgc > 30 ? Math.max(x.bpe, (x.bpe * x.bgcs) / x.bgc) : 0;
    const k: RiverBucket = { t: Date.parse(x.bt), actual: x.bp ?? 0, dust: x.bdust ?? 0, shade: x.bshade ?? 0, wiring: x.bwiring ?? 0,
      unexplained: x.bunexplained ?? 0, cloud: Math.max(0, clear - (x.bpe ?? 0)) };
    river.push(k);
    for (const key of Object.keys(totals) as (keyof typeof totals)[]) totals[key] += (k[key] * 0.25) / 1000;
  }

  // Sun clock, last 14 days
  const t0 = new Date(start - 13 * 86400000).toISOString();
  const { data: hl } = await c.rpc("hourly_loss", { dev: dev.id, t0 });
  const dayStart = Math.floor((start + IST) / 86400000);
  const sunClock: SunClockCell[] = [];
  const map = new Map<string, number>();
  for (const h of (hl ?? []) as { day: string; hr: number; loss: number }[]) {
    const d = Math.floor(Date.parse(h.day + "T00:00:00Z") / 86400000) - dayStart;
    map.set(`${d}:${h.hr}`, h.loss);
  }
  for (let d = -13; d <= 0; d++) for (let hr = 6; hr <= 18; hr++) sunClock.push({ day: d, hour: hr, loss: map.get(`${d}:${hr}`) ?? null });

  const { data: sw } = await c.from("sweeps").select("*").eq("device_id", dev.id).order("t", { ascending: false }).limit(1);
  // Baseline: the best-performing sweep in the last 30 days (closest to a clean panel).
  const { data: sws } = await c.from("sweeps").select("*").eq("device_id", dev.id)
    .gte("t", new Date(now - 30 * 86400000).toISOString()).limit(500);
  let baseline: DbSweep | null = null, best = 0;
  for (const s of (sws ?? []) as DbSweep[]) { const q = s.pexp > 0 ? s.pmax / s.pexp : 0; if (q > best) { best = q; baseline = s; } }

  const { data: ev } = await c.from("events").select("*").eq("device_id", dev.id)
    .gte("t", new Date(now - 30 * 86400000).toISOString()).order("t", { ascending: true }).limit(1000);
  const cases = casesFromEvents((ev ?? []) as DbEvent[]);

  const last = [...readings].reverse()[0];
  const witnesses: Witness[] = witnessesFrom(last, summary.verdict);
  return {
    ...summary, unit: "W", readings, river, riverTotalsKwh: totals,
    sweep: toSweep((sw?.[0] ?? null) as DbSweep | null), baseline: toSweep(baseline), sunClock, witnesses, cases,
    robotProgress: 0, tariff: (site as DbSite).tariff_inr ?? TARIFF,
  };
}

function witnessesFrom(r: Reading | undefined, v: Verdict): Witness[] {
  if (!r) return [];
  const dusty = (r.sr != null && r.sr < 0.95) || (r.di != null && r.di > 15);
  return [
    { layer: "clean", name: "Clean reference cell", value: `${Math.round(r.gc)} W/m²`,
      says: r.gc >= 300 ? "Enough sunlight to judge the panel." : "Too dark to judge.", stance: r.gc >= 300 ? "supports" : "neutral" },
    { layer: "twin", name: "Twin cell", value: r.sr != null ? `${Math.round(r.sr * 100)}% of clean` : "no baseline yet",
      says: r.sr == null ? "Waits for a clean to set its baseline." : r.sr < 0.95 ? "Sees less light than the clean cell: dust." : "Reads the same as the clean cell.",
      stance: r.sr == null ? "offline" : (r.sr < 0.95) === (v === "dust") ? "supports" : "disagrees" },
    { layer: "dust", name: "Optical dust sensor", value: r.di != null ? `${r.di >= 0 ? "+" : ""}${Math.round(r.di)}%` : "no baseline yet",
      says: r.di == null ? "Waits for a clean to set its baseline." : r.di > 15 ? "IR scatter is up: dust on the coupon." : "Glass is clean.",
      stance: r.di == null ? "offline" : (r.di > 15) === (v === "dust") ? "supports" : "disagrees" },
    { layer: "sky", name: "Sky data", value: r.gs != null ? `${Math.round(r.gs)} W/m²` : "offline",
      says: r.gs == null ? "No internet: the clear-sky model stands in." : Math.abs(r.gs / Math.max(r.gc, 1) - 1) < 0.35 ? "Agrees with the clean cell." : "Disagrees with the clean cell.",
      stance: r.gs == null ? "offline" : Math.abs(r.gs / Math.max(r.gc, 1) - 1) < 0.35 ? "supports" : "disagrees" },
  ].map((w) => ({ ...w, stance: dusty && w.layer !== "clean" && w.layer !== "sky" && v !== "dust" ? "disagrees" : w.stance })) as Witness[];
}

function casesFromEvents(ev: DbEvent[]): CaseFile[] {
  const cases: CaseFile[] = [];
  let open: CaseFile | null = null;
  const fmt = (n: unknown) => (typeof n === "number" ? (n * 100).toFixed(0) + "%" : "—");
  for (const e of ev) {
    const t = Date.parse(e.t);
    const d = e.data ?? {};
    if (e.type === "verdict" && ["dust", "shade", "wiring", "ref_fault"].includes(String(d.to))) {
      open = { id: String(e.id), opened: t, cause: d.to as Verdict, title: `${String(d.to).replace("_", " ")} detected`, outcome: "open",
        steps: [{ t, text: String(d.reason ?? "") }] };
      cases.push(open);
    } else if (e.type === "clean_start") {
      if (!open) { open = { id: String(e.id), opened: t, cause: "dust", title: "Cleaning run", outcome: "open", steps: [] }; cases.push(open); }
      open.steps.push({ t, text: `Robot started (${String(d.trigger ?? "")}). PR before: ${fmt(d.pr)}.` });
    } else if (e.type === "clean_done" && open) {
      open.steps.push({ t, text: `Robot docked after ${d.duration_s ?? "?"} s${d.misted ? ", with a mist pass" : ", dry only"}.` });
    } else if (e.type === "recovery" && open) {
      const ok = d.recovered === true;
      open.steps.push({ t, text: ok ? `Output came back: PR ${fmt(d.pre_pr)} → ${fmt(d.post_pr)}. Dust confirmed.` :
        `Output did not come back (PR ${fmt(d.post_pr)}). The cause was not dust.` });
      open.outcome = ok ? "resolved" : "revised";
      open = null;
    } else if (e.type === "robot_fault") {
      cases.push({ id: String(e.id), opened: t, cause: "uncertain", title: "Robot stopped", outcome: "open", steps: [{ t, text: String(d.reason ?? "") }] });
    }
  }
  return cases.reverse().slice(0, 12);
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Rust backend: it already returns SiteSummary / SiteDetail shapes.
type ApiDetail = Partial<SiteDetail> & { summary?: SiteSummary; empty?: boolean };

async function apiSummaries(who?: Caller | null): Promise<SiteSummary[]> {
  return apiGet<SiteSummary[]>("/v1/sites", who);
}

async function apiDetail(id: string, day?: string, who?: Caller | null): Promise<SiteDetail | null> {
  const q = day && /^\d{4}-\d{2}-\d{2}$/.test(day) ? `?day=${day}` : "";
  const d = await apiGet<ApiDetail>(`/v1/sites/${encodeURIComponent(id)}${q}`, who);
  if (d.empty && d.summary) {
    // A site with no dock yet: an empty page that says so.
    return { ...d.summary, unit: "W", readings: [], river: [], riverTotalsKwh: { actual: 0, wiring: 0, shade: 0, dust: 0, unexplained: 0, cloud: 0 },
      sweep: null, baseline: null, sunClock: [], witnesses: [], cases: [], robotProgress: 0, tariff: TARIFF, devices: [], attachments: [] };
  }
  return d as SiteDetail;
}

/**
 * The fleet.
 * * Rust API configured: the signed-in person's org sites (`who`), then the
 *   public demo sites (the simulator streams them through the same pipeline as
 *   a real dock, so they carry live: false). Signed-out visitors see only those.
 * * Otherwise: Supabase live sites (signed in), then the in-browser demo fleet.
 */
export async function getFleet(opts: { live?: boolean; who?: Caller | null } = {}): Promise<SiteSummary[]> {
  if (apiConfigured()) {
    const fail = (e: unknown) => {
      console.error("[data] fleet unavailable:", e instanceof Error ? e.message : e);
      return [] as SiteSummary[];
    };
    const [mine, demo] = await Promise.all([
      opts.who ? apiSummaries(opts.who).catch(fail) : Promise.resolve([] as SiteSummary[]),
      apiSummaries().then((all) => all.filter((x) => !x.live)).catch(fail),
    ]);
    const own = new Set(mine.map((x) => x.id));
    return [...mine.map((x) => ({ ...x, own: true })), ...demo.filter((x) => !own.has(x.id))];
  }
  const live = opts.live === false ? [] : await liveSummaries().catch((e) => {
    console.error("[data] live fleet unavailable:", e instanceof Error ? e.message : e);
    return [];
  });
  return [...live, ...demoFleet(Date.now(), TARIFF)];
}

/**
 * One site. With the Rust API: from the person's org first (`own: true`, so
 * the page offers editing by role), else a public demo site, read-only.
 */
export async function getSite(id: string, opts: { live?: boolean; day?: string; who?: Caller | null } = {}): Promise<SiteDetail | null> {
  if (apiConfigured()) {
    const read = (who?: Caller | null) => apiDetail(id, opts.day, who).catch(async (e) => {
      // A day out of range falls back to the default day.
      if (e instanceof ApiError && e.status === 400 && opts.day) return apiDetail(id, undefined, who).catch(() => null);
      if (!(e instanceof ApiError && (e.status === 404 || e.status === 403))) console.error("[data] site unavailable:", e instanceof Error ? e.message : e);
      return null;
    });
    if (opts.who) {
      const mine = await read(opts.who);
      if (mine) return { ...mine, own: true };
    }
    const d = await read();
    return d && !d.live ? d : null;
  }
  const demo = demoSite(id, Date.now(), TARIFF);
  if (demo) return demo;
  if (opts.live === false) return null;
  return liveDetail(id).catch((e) => {
    console.error("[data] live site unavailable:", e instanceof Error ? e.message : e);
    return null;
  });
}

/** Where the fleet's numbers come from, for the page's tag. */
export function fleetSource(sites: SiteSummary[]) {
  const demo = sites.filter((x) => !x.live).length;
  const live = sites.length - demo;
  if (apiConfigured()) {
    if (!sites.length) return "No sites yet, or the backend is waking up";
    return demo ? `${live} live device${live === 1 ? "" : "s"}, ${demo} simulated docks (streamed through the backend)` : "Live devices";
  }
  return liveConfigured() ? "Live devices first, then demo sites (simulated)" : "Demo data (simulated in the browser)";
}
