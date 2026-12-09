// A simple gate for the live console. When CONSOLE_PASSWORD is set, live
// sites, Add device and the console API routes need a signed-in cookie.
// Demo sites stay public: they are simulated and show off the product.
import "server-only";
import { createHmac, timingSafeEqual } from "node:crypto";
import { cookies } from "next/headers";

const COOKIE = "nx_console";

export function gateEnabled() {
  return Boolean(process.env.CONSOLE_PASSWORD);
}

function sign(value: string) {
  return createHmac("sha256", process.env.CONSOLE_PASSWORD ?? "").update(value).digest("hex");
}

export function passwordOk(given: string) {
  // Equal-length digests, compared in constant time.
  const a = createHmac("sha256", "nexify-pw").update(given).digest();
  const b = createHmac("sha256", "nexify-pw").update(process.env.CONSOLE_PASSWORD ?? "").digest();
  return gateEnabled() && timingSafeEqual(a, b);
}

export async function signIn() {
  (await cookies()).set(COOKIE, sign("ok"), { httpOnly: true, sameSite: "lax", secure: process.env.NODE_ENV === "production", path: "/", maxAge: 60 * 60 * 24 * 14 });
}

export async function signOut() {
  (await cookies()).delete(COOKIE);
}

export async function signedIn() {
  if (!gateEnabled()) return true;
  const v = (await cookies()).get(COOKIE)?.value ?? "";
  const want = sign("ok");
  return v.length === want.length && timingSafeEqual(Buffer.from(v), Buffer.from(want));
}
