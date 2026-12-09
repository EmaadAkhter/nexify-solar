// Shared data shapes for the dashboard. Live data (Supabase) and demo data
// (the simulator) both produce exactly these.

export type Verdict =
  | "starting" | "healthy" | "low_light" | "cloud" | "dust"
  | "shade" | "wiring" | "ref_fault" | "uncertain" | "watching";

export type Action =
  | "none" | "clean_scheduled" | "cleaning" | "check_shade"
  | "call_installer" | "clean_ref_cell" | "verifying";

export type RobotState =
  | "docked" | "homing" | "dry_out" | "dry_back" | "checking"
  | "mist_out" | "mist_back" | "fault" | "aborting";

/** One sample from the dock (every 10 s live; every 5 min in the demo). */
export interface Reading {
  t: number;            // ms since epoch
  p: number;            // measured power, W
  pe: number;           // expected power from sunlight, W
  pClear: number;       // power a clear sky would give, W
  pr: number | null;
  gc: number;           // clean reference cell, W/m²
  gt: number;           // twin cell, W/m²
  gs: number | null;    // sky data, W/m²
  gcs: number;          // clear-sky model, W/m²
  sr: number | null;    // soiling ratio
  di: number | null;    // dust index %
  tp: number | null;    // panel °C
  vd: Verdict;
}

export interface Sweep {
  t: number;
  g: number;
  voc: number; isc: number; pmax: number; vmp: number; imp: number;
  ff: number; rs: number; humps: number; pexp: number;
  v: number[]; i: number[];
}

/** Energy split for one time bucket of the loss river, all in W (average). */
export interface RiverBucket {
  t: number;
  actual: number;
  wiring: number;
  shade: number;
  dust: number;
  unexplained: number;
  cloud: number;        // weather: clear-sky potential minus expected. Not a fault.
}

export type Cause = "wiring" | "shade" | "dust" | "cloud";

export interface Witness {
  layer: "clean" | "twin" | "dust" | "sky";
  name: string;
  value: string;                    // e.g. "842 W/m²"
  says: string;                     // plain testimony
  stance: "supports" | "disagrees" | "neutral" | "offline";
}

export interface CaseFile {
  id: string;
  opened: number;
  cause: Verdict;
  title: string;
  steps: { t: number; text: string }[];
  outcome: "open" | "resolved" | "revised";
  kwhRecoveredPerDay?: number;
  waterL?: number;
  /** Rust API: who acknowledged it, and people's notes. */
  acked?: { t: number; by: string } | null;
  notes?: { t: number; by: string; text: string }[];
}

export interface SiteSummary {
  /** In the signed-in person's org (editable by role), not a public demo site. */
  own?: boolean;
  id: string;
  name: string;
  city: string;
  systemKw: number;
  installer: string;
  live: boolean;            // real device, not simulated
  lastSeen: number | null;
  verdict: Verdict;
  confidence: number;
  action: Action;
  reason: string;
  pr: number | null;
  lossPct: number;
  kwhToday: number;
  kwhLostToday: number;     // to faults (dust, shade, wiring, unexplained), not cloud
  inrLostPerDay: number;
  robot: RobotState;
  nextCleanAt: number | null;
  deviceId?: string | null;
}

export interface SunClockCell { day: number; hour: number; loss: number | null }

export interface SiteDetail extends SiteSummary {
  unit: "W" | "kW";
  readings: Reading[];
  river: RiverBucket[];
  riverTotalsKwh: Record<Cause | "actual" | "unexplained", number>;
  sweep: Sweep | null;
  baseline: Sweep | null;
  sunClock: SunClockCell[];
  witnesses: Witness[];
  cases: CaseFile[];
  robotProgress: number;
  tariff: number;
  /** One I–V sweep per day (the brightest), oldest first: the 3D history surface. */
  ivHistory?: IvDay[];
  // Live sites only (Rust API): the site's devices and what is attached to the dock.
  devices?: { device_id: string; kind: string | null; name: string | null }[];
  attachments?: Attachment[];
  boxCheck?: string | null;
  /** Rust API: the local day this page shows (picked with ?day=YYYY-MM-DD). */
  day?: SiteDay;
  lat?: number | null;
  lon?: number | null;
}

export interface SiteDay {
  date: string;      // YYYY-MM-DD, site-local
  start: number;     // ms
  end: number;       // ms (now, for today)
  isToday: boolean;
  oldest: string;    // earliest day with readings
}

export interface Attachment {
  dock_id: string;
  slot: string;
  kind: string | null;
  serial: string | null;
  status: string | null;
  first_seen: string | null;
  last_seen: string | null;
}

export interface IvDay { t: number; g: number; v: number[]; i: number[]; pmax: number; ff: number }
