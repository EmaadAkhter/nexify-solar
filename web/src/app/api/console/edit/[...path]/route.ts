// Console edits, proxied to the Rust backend with the server-side token.
// Only these shapes pass; anything else is refused here.
import { NextResponse } from "next/server";
import { ApiError, apiConfigured, apiGet, apiSend } from "@/lib/api";
import { signedIn } from "@/lib/access";

const SEG = "[A-Za-z0-9_-]{1,80}";
const ALLOWED: { method: string; re: RegExp }[] = [
  { method: "PATCH", re: new RegExp(`^sites/${SEG}$`) },
  { method: "POST", re: new RegExp(`^sites/${SEG}/cases/[0-9a-f-]{36}/(ack|notes)$`) },
  { method: "PATCH", re: new RegExp(`^devices/${SEG}$`) },
  { method: "DELETE", re: new RegExp(`^devices/${SEG}$`) },
  { method: "POST", re: new RegExp(`^devices/${SEG}/commands$`) },
  { method: "GET", re: new RegExp(`^devices/${SEG}/commands$`) },
  { method: "POST", re: new RegExp(`^devices/${SEG}/commands/[0-9a-f-]{36}/cancel$`) },
];

async function handle(req: Request, ctx: { params: Promise<{ path: string[] }> }) {
  if (!(await signedIn())) return NextResponse.json({ error: "Sign in first." }, { status: 401 });
  if (!apiConfigured()) return NextResponse.json({ error: "The live backend is not configured (NEXIFY_API_URL)." }, { status: 503 });
  const path = (await ctx.params).path.join("/");
  const method = req.method as "GET" | "PATCH" | "POST" | "DELETE";
  if (!ALLOWED.some((a) => a.method === method && a.re.test(path))) return NextResponse.json({ error: "Not allowed." }, { status: 404 });
  if (method === "GET") {
    try { return NextResponse.json(await apiGet(`/v1/${path}`)); } catch (e) {
      return NextResponse.json({ error: e instanceof Error ? e.message : "Backend unreachable." }, { status: e instanceof ApiError ? e.status : 502 });
    }
  }
  const text = method === "DELETE" ? "" : await req.text();
  if (text.length > 8000) return NextResponse.json({ error: "Too large." }, { status: 413 });
  let body: unknown = undefined;
  if (text) {
    try { body = JSON.parse(text); } catch { return NextResponse.json({ error: "Body must be JSON." }, { status: 400 }); }
  }
  try {
    return NextResponse.json(await apiSend(method, `/v1/${path}`, body));
  } catch (e) {
    const status = e instanceof ApiError ? e.status : 502;
    return NextResponse.json({ error: e instanceof Error ? e.message : "Backend unreachable." }, { status });
  }
}

export const GET = handle;
export const PATCH = handle;
export const POST = handle;
export const DELETE = handle;
