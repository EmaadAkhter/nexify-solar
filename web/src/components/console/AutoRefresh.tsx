"use client";
import { usePathname, useRouter } from "next/navigation";
import { useEffect, useRef, useState } from "react";

/**
 * Keeps the console fresh. With the live backend it listens to the device
 * stream: each `site` event carries that site's new summary. It is passed on
 * as a window event ("nexify:site"), so the fleet page updates the row in
 * place, and a site page re-renders only when its own site reports.
 * Without the backend it polls.
 */
export const SITE_EVENT = "nexify:site";
export function AutoRefresh({ seconds = 20, live = false }: { seconds?: number; live?: boolean }) {
  const router = useRouter();
  const [at, setAt] = useState<string>("");
  const [streaming, setStreaming] = useState(false);
  const pending = useRef<ReturnType<typeof setTimeout> | null>(null);
  const path = useRef("");
  path.current = usePathname();

  useEffect(() => {
    const tick = () => setAt(new Intl.DateTimeFormat("en-IN", { hour: "2-digit", minute: "2-digit", second: "2-digit", hour12: false, timeZone: "Asia/Kolkata" }).format(new Date()));
    const refresh = () => { router.refresh(); tick(); };
    tick();
    let es: EventSource | null = null;
    if (live && typeof EventSource !== "undefined") {
      es = new EventSource("/api/console/stream");
      es.onopen = () => setStreaming(true);
      es.onerror = () => setStreaming(false);
      es.addEventListener("site", (ev) => {
        let site: { id?: string } | null = null;
        try { site = JSON.parse((ev as MessageEvent).data); } catch { return; }
        if (!site?.id) return;
        window.dispatchEvent(new CustomEvent(SITE_EVENT, { detail: site }));
        tick();
        // A site page re-renders when its own site reports (debounced).
        if (path.current === `/console/${site.id}` && !pending.current) {
          pending.current = setTimeout(() => { pending.current = null; refresh(); }, 1500);
        }
      });
    }
    const id = setInterval(refresh, (live ? Math.max(seconds, 60) : seconds) * 1000);
    return () => { clearInterval(id); es?.close(); if (pending.current) clearTimeout(pending.current); };
  }, [router, seconds, live]);

  return (
    <span aria-live="off" style={{ display: "inline-flex", alignItems: "center", gap: 8 }}>
      {live && <span title={streaming ? "Live: updates as docks report" : "Reconnecting…"} style={{ width: 8, height: 8, borderRadius: 8, background: streaming ? "var(--v-healthy)" : "var(--ink-3)" }} />}
      Updated {at} IST
    </span>
  );
}
