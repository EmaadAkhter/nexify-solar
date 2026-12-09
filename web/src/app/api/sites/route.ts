import { NextResponse } from "next/server";
import { getFleet } from "@/lib/data";

export const dynamic = "force-dynamic";

export async function GET() {
  return NextResponse.json(await getFleet());
}
