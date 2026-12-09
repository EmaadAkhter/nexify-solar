// The Rust backend (backend/). Server-only: the org token never reaches the
// browser. Set NEXIFY_API_URL and NEXIFY_API_TOKEN to use it.
import "server-only";

export function apiConfigured() {
  return Boolean(process.env.NEXIFY_API_URL && process.env.NEXIFY_API_TOKEN);
}

/** LIVE_STREAM=off: poll instead of holding a stream open (keeps Vercel Hobby inside its free function hours). */
export function liveStreamOn() {
  return apiConfigured() && process.env.LIVE_STREAM !== "off";
}

function base() {
  return (process.env.NEXIFY_API_URL ?? "").replace(/\/+$/, "");
}

function headers(extra?: Record<string, string>) {
  return { authorization: `Bearer ${process.env.NEXIFY_API_TOKEN ?? ""}`, ...extra };
}

export class ApiError extends Error {
  constructor(public status: number, message: string) { super(message); }
}

async function parse<T>(r: Response): Promise<T> {
  const body = await r.json().catch(() => null);
  if (!r.ok) throw new ApiError(r.status, (body && typeof body.error === "string" && body.error) || `API error ${r.status}`);
  return body as T;
}

export async function apiGet<T>(path: string): Promise<T> {
  const r = await fetch(base() + path, { headers: headers(), cache: "no-store", signal: AbortSignal.timeout(8000) });
  return parse<T>(r);
}

export async function apiPost<T>(path: string, body: unknown): Promise<T> {
  const r = await fetch(base() + path, {
    method: "POST", headers: headers({ "content-type": "application/json" }), body: JSON.stringify(body),
    cache: "no-store", signal: AbortSignal.timeout(10000),
  });
  return parse<T>(r);
}

/** Open the backend's live SSE stream (proxied by /api/console/stream). */
export function apiStream(signal: AbortSignal) {
  return fetch(base() + "/v1/stream", { headers: headers({ accept: "text/event-stream" }), cache: "no-store", signal });
}

export async function apiSend<T>(method: "PATCH" | "POST" | "DELETE", path: string, body?: unknown): Promise<T> {
  const r = await fetch(base() + path, {
    method, headers: headers(body === undefined ? undefined : { "content-type": "application/json" }),
    body: body === undefined ? undefined : JSON.stringify(body), cache: "no-store", signal: AbortSignal.timeout(10000),
  });
  return parse<T>(r);
}
