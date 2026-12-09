import { NextResponse } from "next/server";
import { apiConfigured, apiGet, errorBody } from "@/lib/api";
import { caller } from "@/lib/access";

export async function GET(req: Request) {
  if (!apiConfigured()) return NextResponse.json({ error: "The live backend is not configured (NEXIFY_API_URL)." }, { status: 503 });
  const who = await caller();
  if (!who) return NextResponse.json({ error: "Sign in first." }, { status: 401 });
  const code = new URL(req.url).searchParams.get("code") ?? "";
  try {
    return NextResponse.json(await apiGet(`/v1/claim/${encodeURIComponent(code)}`, who));
  } catch (e) {
    const { status, error } = errorBody(e);
    return NextResponse.json({ error }, { status });
  }
}
