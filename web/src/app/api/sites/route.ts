import { NextResponse } from "next/server";
import { signedIn } from "@/lib/access";
import { getFleet } from "@/lib/data";

export const dynamic = "force-dynamic";

export async function GET() {
  // Live sites only for a signed-in console; demo sites for everyone.
  return NextResponse.json(await getFleet({ live: await signedIn() }));
}
