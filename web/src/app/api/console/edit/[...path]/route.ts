// Console edits, proxied to the Rust backend as the signed-in person (the
// backend checks their role in the org they are working in).
// Only these shapes pass; anything else is refused here.
import { NextResponse } from "next/server";
import { apiConfigured, apiGet, apiSend, errorBody } from "@/lib/api";
import { caller } from "@/lib/access";

const SEG = "[A-Za-z0-9_-]{1,80}";
const ALLOWED: { method: string; re: RegExp }[] = [
  { method: "PATCH", re: new RegExp(`^sites/${SEG}$`) },
  { method: "POST", re: new RegExp(`^sites/${SEG}/cases/[0-9a-f-]{36}/(ack|notes)$`) },
  { method: "PATCH", re: new RegExp(`^devices/${SEG}$`) },
  { method: "DELETE", re: new RegExp(`^devices/${SEG}$`) },
  { method: "POST", re: new RegExp(`^devices/${SEG}/commands$`) },
  { method: "GET", re: new RegExp(`^devices/${SEG}/commands$`) },
  { method: "POST", re: new RegExp(`^devices/${SEG}/commands/[0-9a-f-]{36}/cancel$`) },
  { method: "GET", re: /^firmware$/ },
  { method: "POST", re: new RegExp(`^devices/${SEG}/firmware$`) },
  { method: "DELETE", re: new RegExp(`^devices/${SEG}/firmware$`) },
  { method: "GET", re: /^org\/alerts$/ },
  { method: "PATCH", re: /^org\/alerts$/ },
  { method: "POST", re: /^org\/alerts\/test$/ },
];

async function handle(req: Request, ctx: { params: Promise<{ path: string[] }> }) {
  if (!apiConfigured()) return NextResponse.json({ error: "The live backend is not configured (NEXIFY_API_URL)." }, { status: 503 });
  const who = await caller();
  if (!who) return NextResponse.json({ error: "Sign in first." }, { status: 401 });
  const path = (await ctx.params).path.join("/");
  const method = req.method as "GET" | "PATCH" | "POST" | "DELETE";
  if (!ALLOWED.some((a) => a.method === method && a.re.test(path))) return NextResponse.json({ error: "Not allowed." }, { status: 404 });
  if (method === "GET") {
    try { return NextResponse.json(await apiGet(`/v1/${path}`, who)); } catch (e) {
      const { status, error } = errorBody(e);
      return NextResponse.json({ error }, { status });
    }
  }
  const text = method === "DELETE" ? "" : await req.text();
  if (text.length > 8000) return NextResponse.json({ error: "Too large." }, { status: 413 });
  let body: unknown = undefined;
  if (text) {
    try { body = JSON.parse(text); } catch { return NextResponse.json({ error: "Body must be JSON." }, { status: 400 }); }
  }
  try {
    return NextResponse.json(await apiSend(method, `/v1/${path}`, body, who));
  } catch (e) {
    const { status, error } = errorBody(e);
    return NextResponse.json({ error }, { status });
  }
}

export const GET = handle;
export const PATCH = handle;
export const POST = handle;
export const DELETE = handle;
