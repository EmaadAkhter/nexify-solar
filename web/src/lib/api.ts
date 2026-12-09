// The Rust backend (backend/). Server-only: no token ever reaches the browser.
// * NEXIFY_API_TOKEN is an org token the server uses for the public demo
//   fleet and for the founding-team join (see access.ts).
// * A signed-in person's own requests carry their session token and the org
//   they are working in, so the backend checks their role on every call.
import "server-only";

export function apiConfigured() {
  return Boolean(process.env.NEXIFY_API_URL && process.env.NEXIFY_API_TOKEN);
}

/** LIVE_STREAM=off: poll instead of holding a stream open (keeps Vercel Hobby inside its free function hours). */
export function liveStreamOn() {
  return apiConfigured() && process.env.LIVE_STREAM !== "off";
}

/** Who a request is made for: a session token and the org picked in the console. */
export interface Caller { token: string; org?: string | null }

function base() {
  return (process.env.NEXIFY_API_URL ?? "").replace(/\/+$/, "");
}

function headers(who: Caller | null | undefined, extra?: Record<string, string>): Record<string, string> {
  const h: Record<string, string> = { authorization: `Bearer ${who?.token ?? process.env.NEXIFY_API_TOKEN ?? ""}`, ...extra };
  if (who?.org) h["x-org"] = who.org;
  return h;
}

export class ApiError extends Error {
  constructor(public status: number, message: string) { super(message); }
}

async function parse<T>(r: Response): Promise<T> {
  const body = await r.json().catch(() => null);
  if (!r.ok) throw new ApiError(r.status, (body && typeof body.error === "string" && body.error) || `API error ${r.status}`);
  return body as T;
}

/** Render's free plan sleeps; the first request after a nap can take most of a minute. */
const WAKE_MS = 25000;

export async function apiGet<T>(path: string, who?: Caller | null): Promise<T> {
  const r = await fetch(base() + path, { headers: headers(who), cache: "no-store", signal: AbortSignal.timeout(WAKE_MS) });
  return parse<T>(r);
}

export async function apiPost<T>(path: string, body: unknown, who?: Caller | null): Promise<T> {
  return apiSend<T>("POST", path, body, who);
}

/** Open the backend's live SSE stream (proxied by /api/console/stream). */
export function apiStream(signal: AbortSignal, who?: Caller | null) {
  return fetch(base() + "/v1/stream", { headers: headers(who, { accept: "text/event-stream" }), cache: "no-store", signal });
}

export async function apiSend<T>(method: "PATCH" | "POST" | "DELETE", path: string, body?: unknown, who?: Caller | null): Promise<T> {
  const r = await fetch(base() + path, {
    method, headers: headers(who, body === undefined ? undefined : { "content-type": "application/json" }),
    body: body === undefined ? undefined : JSON.stringify(body), cache: "no-store", signal: AbortSignal.timeout(WAKE_MS),
  });
  return parse<T>(r);
}

/** A route handler's answer for a failed backend call. */
export function errorBody(e: unknown) {
  return { status: e instanceof ApiError ? e.status : 502, error: e instanceof Error && e.name !== "TimeoutError" ? e.message : "The backend did not answer. It may be waking up: try again in a minute." };
}
