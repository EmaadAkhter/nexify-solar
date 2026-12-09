// Who is looking at the console.
//
// * With the Rust backend (NEXIFY_API_URL): people have accounts. Signing in
//   stores the backend's session token in an httpOnly cookie; every console
//   request is made with it, in the org picked in the header (nx_org cookie),
//   and the backend checks the person's role in that org.
// * Without it (demo/Supabase mode): the old single CONSOLE_PASSWORD gate.
//
// Demo sites stay public either way: they are simulated and show off the product.
import "server-only";
import { cache } from "react";
import { createHmac, timingSafeEqual } from "node:crypto";
import { cookies } from "next/headers";
import { ApiError, apiConfigured, apiGet, type Caller } from "./api";

const SESSION = "nx_session";
const ORG = "nx_org";
const LEGACY = "nx_console";

export type Role = "viewer" | "operator" | "admin" | "owner";
const RANK: Record<Role, number> = { viewer: 0, operator: 1, admin: 2, owner: 3 };
export function atLeast(role: Role | null | undefined, need: Role) {
  return role ? RANK[role] >= RANK[need] : false;
}

export interface OrgRef { id: string; name: string; role: Role }
export interface Viewer {
  user: { id: string; email: string; name: string };
  orgs: OrgRef[];
  /** The org being worked in; null when the person belongs to none. */
  org: OrgRef | null;
  token: string;
}

export function accountsEnabled() {
  return apiConfigured();
}

/** The old shared-password gate, used only without the backend. */
export function gateEnabled() {
  return !accountsEnabled() && Boolean(process.env.CONSOLE_PASSWORD);
}

/** Is the founding-team password set? It lets a signed-in person join the server's own org. */
export function teamPasswordSet() {
  return Boolean(process.env.CONSOLE_PASSWORD);
}

const cookieOpts = (days: number) => ({
  httpOnly: true, sameSite: "lax" as const, secure: process.env.NODE_ENV === "production", path: "/", maxAge: 60 * 60 * 24 * days,
});

/** The signed-in person, looked up once per request. */
export const viewer = cache(async (): Promise<Viewer | null> => {
  if (!accountsEnabled()) return null;
  const jar = await cookies();
  const token = jar.get(SESSION)?.value;
  if (!token) return null;
  try {
    const me = await apiGet<{ user: Viewer["user"]; orgs: OrgRef[] }>("/v1/me", { token });
    const want = jar.get(ORG)?.value;
    const org = me.orgs.find((o) => o.id === want) ?? me.orgs[0] ?? null;
    return { ...me, org, token };
  } catch (e) {
    if (!(e instanceof ApiError && e.status === 401)) console.error("[access] /v1/me failed:", e instanceof Error ? e.message : e);
    return null;
  }
});

/** The caller for backend requests made on the signed-in person's behalf. */
export async function caller(): Promise<Caller | null> {
  const v = await viewer();
  return v?.org ? { token: v.token, org: v.org.id } : null;
}

export async function signedIn() {
  if (accountsEnabled()) return Boolean(await viewer());
  if (!gateEnabled()) return true;
  const v = (await cookies()).get(LEGACY)?.value ?? "";
  const want = legacySign("ok");
  return v.length === want.length && timingSafeEqual(Buffer.from(v), Buffer.from(want));
}

/** The role in the current org (legacy mode: whoever is in is an owner). */
export async function currentRole(): Promise<Role | null> {
  if (accountsEnabled()) return (await viewer())?.org?.role ?? null;
  return (await signedIn()) ? "owner" : null;
}

export async function startSession(token: string, org?: string) {
  const jar = await cookies();
  jar.set(SESSION, token, cookieOpts(30));
  if (org) jar.set(ORG, org, cookieOpts(365));
}

export async function endSession() {
  const jar = await cookies();
  jar.delete(SESSION);
  jar.delete(LEGACY);
}

export async function pickOrg(org: string) {
  (await cookies()).set(ORG, org, cookieOpts(365));
}

export async function sessionToken() {
  return (await cookies()).get(SESSION)?.value ?? null;
}

// ---- the old shared password -------------------------------------------------
function legacySign(value: string) {
  return createHmac("sha256", process.env.CONSOLE_PASSWORD ?? "").update(value).digest("hex");
}

export function passwordOk(given: string) {
  // Equal-length digests, compared in constant time.
  const a = createHmac("sha256", "nexify-pw").update(given).digest();
  const b = createHmac("sha256", "nexify-pw").update(process.env.CONSOLE_PASSWORD ?? "").digest();
  return teamPasswordSet() && timingSafeEqual(a, b);
}

export async function legacySignIn() {
  (await cookies()).set(LEGACY, legacySign("ok"), cookieOpts(14));
}

/** Only same-site console paths are followed after signing in. */
export function safeNext(next: unknown, fallback = "/console") {
  const n = typeof next === "string" ? next : "";
  return n.startsWith("/console") && !n.startsWith("//") && !n.includes("\\") ? n : fallback;
}
