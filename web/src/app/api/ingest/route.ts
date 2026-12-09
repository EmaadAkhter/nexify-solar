// POST /api/ingest — the dock uploads here (CLOUD_INGEST_URL in secrets.h).
// Headers: x-device-id, x-device-key. Body: {"device","fw","items":[...]}
// items: {"k":"r",...} reading · {"k":"s",...} I–V sweep · {"k":"e",...} event
import { createHash, timingSafeEqual } from "node:crypto";
import { NextResponse } from "next/server";
import { db } from "@/lib/data";

export const runtime = "nodejs";

type Item = Record<string, unknown> & { k: string; t: number };
const READING_KEYS = ["v", "i", "p", "pe", "pr", "lo", "gc", "gt", "gs", "gcs", "el", "sr", "di", "tp", "ta", "vd", "cf", "ac", "rb", "ly"];
const SWEEP_KEYS = ["g", "tc", "voc", "isc", "pmax", "vmp", "imp", "ff", "rs", "humps", "pexp", "ms", "v", "i"];

function pick(o: Item, keys: string[]) {
  const out: Record<string, unknown> = {};
  for (const k of keys) if (k in o) out[k] = o[k];
  return out;
}

export async function POST(req: Request) {
  const c = db();
  if (!c) return NextResponse.json({ error: "Live storage is not configured (SUPABASE_URL)." }, { status: 503 });
  const id = req.headers.get("x-device-id") ?? "";
  const key = req.headers.get("x-device-key") ?? "";
  if (!id || !key) return NextResponse.json({ error: "Missing x-device-id or x-device-key." }, { status: 401 });

  const { data: dev } = await c.from("devices").select("id, key_hash").eq("id", id).maybeSingle();
  const given = createHash("sha256").update(key).digest();
  const stored = dev ? Buffer.from(String(dev.key_hash), "hex") : Buffer.alloc(32);
  if (!dev || stored.length !== given.length || !timingSafeEqual(stored, given))
    return NextResponse.json({ error: "Unknown device or wrong key." }, { status: 401 });

  let body: { fw?: string; items?: Item[] };
  try { body = await req.json(); } catch { return NextResponse.json({ error: "Body is not JSON." }, { status: 400 }); }
  const items = Array.isArray(body.items) ? body.items.slice(0, 500) : [];
  const ts = (t: unknown) => (typeof t === "number" && t > 1.6e9 ? new Date(t * 1000).toISOString() : null);

  const readings = items.filter((x) => x.k === "r" && ts(x.t)).map((x) => ({ device_id: id, t: ts(x.t), ...pick(x, READING_KEYS) }));
  const sweeps = items.filter((x) => x.k === "s" && ts(x.t)).map((x) => ({ device_id: id, t: ts(x.t), ...pick(x, SWEEP_KEYS) }));
  const events = items.filter((x) => x.k === "e" && ts(x.t)).map((x) => ({ device_id: id, t: ts(x.t), type: String(x.type ?? "unknown"), data: x.data ?? null }));

  const errors: string[] = [];
  if (readings.length) { const { error } = await c.from("readings").upsert(readings, { onConflict: "device_id,t", ignoreDuplicates: true }); if (error) errors.push(error.message); }
  if (sweeps.length) { const { error } = await c.from("sweeps").insert(sweeps); if (error) errors.push(error.message); }
  if (events.length) { const { error } = await c.from("events").insert(events); if (error) errors.push(error.message); }
  await c.from("devices").update({ last_seen: new Date().toISOString(), fw: body.fw ?? null }).eq("id", id);

  if (errors.length) return NextResponse.json({ error: errors.join("; ") }, { status: 500 });
  return NextResponse.json({ ok: true, readings: readings.length, sweeps: sweeps.length, events: events.length });
}
