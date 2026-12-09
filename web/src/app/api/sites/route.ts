import { NextResponse } from "next/server";
import { caller, signedIn } from "@/lib/access";
import { getFleet } from "@/lib/data";

export const dynamic = "force-dynamic";

export async function GET() {
  // Your org's sites when signed in; demo sites for everyone.
  return NextResponse.json(await getFleet({ live: await signedIn(), who: await caller() }));
}
