import { NextResponse } from "next/server";
import { apiConfigured, apiPost, errorBody } from "@/lib/api";
import { caller } from "@/lib/access";

/** Claim a dock into the signed-in person's current org (the backend checks they are an admin). */
export async function POST(req: Request) {
  if (!apiConfigured()) return NextResponse.json({ error: "The live backend is not configured (NEXIFY_API_URL)." }, { status: 503 });
  const who = await caller();
  if (!who) return NextResponse.json({ error: "Sign in first." }, { status: 401 });
  const body = await req.json().catch(() => null);
  if (!body || typeof body.code !== "string") return NextResponse.json({ error: "Missing code." }, { status: 400 });
  // Pass only the fields the backend expects.
  const site = body.site && typeof body.site === "object" ? {
    name: String(body.site.name ?? "").slice(0, 80), city: String(body.site.city ?? "").slice(0, 60),
    systemKw: Number(body.site.systemKw) || undefined, tariffInr: Number(body.site.tariffInr) || undefined,
  } : undefined;
  try {
    return NextResponse.json(await apiPost("/v1/claim", {
      code: body.code, siteId: typeof body.siteId === "string" ? body.siteId : undefined, site, name: String(body.name ?? "").slice(0, 60),
    }, who));
  } catch (e) {
    const { status, error } = errorBody(e);
    return NextResponse.json({ error }, { status });
  }
}
