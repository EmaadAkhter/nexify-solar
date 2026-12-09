// Browser helper for console edits (goes through /api/console/edit).
export async function edit<T = Record<string, unknown>>(method: "GET" | "PATCH" | "POST" | "DELETE", path: string, body?: unknown): Promise<T> {
  const r = await fetch(`/api/console/edit/${path}`, {
    method, headers: body === undefined ? undefined : { "content-type": "application/json" },
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  const j = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(typeof j.error === "string" ? j.error : `Failed (${r.status})`);
  return j as T;
}

/** The name people sign notes with, remembered in this browser. */
export function myName() {
  if (typeof window === "undefined") return "";
  return window.localStorage.getItem("nexify:name") ?? "";
}
export function setMyName(n: string) {
  window.localStorage.setItem("nexify:name", n.trim().slice(0, 40));
}
