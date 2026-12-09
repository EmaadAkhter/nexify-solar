import { NextResponse } from "next/server";
import { ApiError, apiConfigured, apiGet } from "@/lib/api";
import { signedIn } from "@/lib/access";

export async function GET(req: Request) {
  if (!(await signedIn())) return NextResponse.json({ error: "Sign in first." }, { status: 401 });
  if (!apiConfigured()) return NextResponse.json({ error: "The live backend is not configured (NEXIFY_API_URL)." }, { status: 503 });
  const code = new URL(req.url).searchParams.get("code") ?? "";
  try {
    return NextResponse.json(await apiGet(`/v1/claim/${encodeURIComponent(code)}`));
  } catch (e) {
    const status = e instanceof ApiError ? e.status : 502;
    return NextResponse.json({ error: e instanceof Error ? e.message : "Backend unreachable." }, { status });
  }
}
