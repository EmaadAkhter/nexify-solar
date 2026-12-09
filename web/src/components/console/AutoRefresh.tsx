"use client";
import { useRouter } from "next/navigation";
import { useEffect, useRef, useState } from "react";

/**
 * Keeps the console fresh. With the live backend it listens to the device
 * stream and refreshes as soon as a dock reports; otherwise it polls.
 */
export function AutoRefresh({ seconds = 20, live = false }: { seconds?: number; live?: boolean }) {
  const router = useRouter();
  const [at, setAt] = useState<string>("");
  const [streaming, setStreaming] = useState(false);
  const pending = useRef<ReturnType<typeof setTimeout> | null>(null);

  useEffect(() => {
    const tick = () => setAt(new Intl.DateTimeFormat("en-IN", { hour: "2-digit", minute: "2-digit", second: "2-digit", hour12: false, timeZone: "Asia/Kolkata" }).format(new Date()));
    const refresh = () => { router.refresh(); tick(); };
    tick();
    let es: EventSource | null = null;
    if (live && typeof EventSource !== "undefined") {
      es = new EventSource("/api/console/stream");
      es.onopen = () => setStreaming(true);
      es.onerror = () => setStreaming(false);
      // Several docks can report in the same second: refresh once.
      es.addEventListener("state", () => {
        if (pending.current) return;
        pending.current = setTimeout(() => { pending.current = null; refresh(); }, 1500);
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
