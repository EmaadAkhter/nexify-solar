// POST /api/pilot — the "Request a pilot" form.
// Stores the request in Supabase when configured and emails it via Resend
// when RESEND_API_KEY and PILOT_INBOX are set, from PILOT_EMAIL_FROM (a
// sender on a domain verified in Resend; without it, Resend's test sender,
// which only reaches the Resend account's own address). Without either, it still
// answers ok so the site can be demonstrated, and says where it went.
import { NextResponse } from "next/server";
import { db } from "@/lib/data";

export async function POST(req: Request) {
  let f: Record<string, string>;
  try { f = await req.json(); } catch { return NextResponse.json({ error: "Send the form as JSON." }, { status: 400 }); }
  const clean = (s: unknown, n = 300) => String(s ?? "").slice(0, n).trim();
  const row = {
    name: clean(f.name, 120), company: clean(f.company, 160), email: clean(f.email, 160), phone: clean(f.phone, 40),
    role: clean(f.role, 60), sites: Number.parseInt(clean(f.sites, 6)) || null, message: clean(f.message, 2000),
  };
  if (!row.name || !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(row.email))
    return NextResponse.json({ error: "Add your name and a working email so we can reply." }, { status: 400 });

  let stored = false, emailed = false;
  const c = db();
  if (c) stored = !(await c.from("pilot_requests").insert(row)).error;
  if (process.env.RESEND_API_KEY && process.env.PILOT_INBOX) {
    const r = await fetch("https://api.resend.com/emails", {
      method: "POST",
      headers: { Authorization: `Bearer ${process.env.RESEND_API_KEY}`, "Content-Type": "application/json" },
      body: JSON.stringify({
        from: process.env.PILOT_EMAIL_FROM || "Nexify pilots <onboarding@resend.dev>",
        to: process.env.PILOT_INBOX.split(",").map((x) => x.trim()).filter(Boolean), reply_to: row.email,
        subject: `Pilot request: ${row.company || row.name}`,
        text: Object.entries(row).map(([k, v]) => `${k}: ${v ?? ""}`).join("\n"),
      }),
    }).catch(() => null);
    emailed = !!r?.ok;
  }
  return NextResponse.json({ ok: true, stored, emailed });
}
