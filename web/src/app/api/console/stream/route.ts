// Live device updates for the browser: proxies the backend's SSE stream so
// the session token stays on the server.
import { liveStreamOn, apiStream } from "@/lib/api";
import { caller } from "@/lib/access";

export const dynamic = "force-dynamic";
// Vercel ends a function at its max duration; the browser then reconnects.
export const maxDuration = 300;

export async function GET(req: Request) {
  const who = liveStreamOn() ? await caller() : null;
  if (!who) return new Response("live stream unavailable", { status: 204 });
  const ctrl = new AbortController();
  req.signal.addEventListener("abort", () => ctrl.abort());
  try {
    const upstream = await apiStream(ctrl.signal, who);
    if (!upstream.ok || !upstream.body) return new Response("backend stream unavailable", { status: 502 });
    return new Response(upstream.body, {
      headers: { "content-type": "text/event-stream", "cache-control": "no-cache, no-transform", "x-accel-buffering": "no" },
    });
  } catch {
    return new Response("backend stream unavailable", { status: 502 });
  }
}
