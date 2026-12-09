import { NextResponse } from "next/server";
import { caller, signedIn } from "@/lib/access";
import { getSite } from "@/lib/data";

export const dynamic = "force-dynamic";

export async function GET(_req: Request, ctx: { params: Promise<{ id: string }> }) {
  const { id } = await ctx.params;
  const site = await getSite(id, { live: await signedIn(), who: await caller() });
  if (!site) return NextResponse.json({ error: "No site with that id." }, { status: 404 });
  return NextResponse.json(site);
}
