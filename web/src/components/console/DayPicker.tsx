"use client";
// Pick the day a site page shows: previous/next day, or any date back to
// the oldest stored reading. The choice lives in the URL (?day=YYYY-MM-DD).
import { usePathname, useRouter } from "next/navigation";
import { useTransition } from "react";
import type { SiteDay } from "@/lib/types";
import s from "./console.module.css";

function shift(date: string, days: number) {
  const d = new Date(`${date}T12:00:00Z`);
  d.setUTCDate(d.getUTCDate() + days);
  return d.toISOString().slice(0, 10);
}

export function DayPicker({ day, today }: { day: SiteDay; today: string }) {
  const router = useRouter();
  const path = usePathname();
  const [busy, start] = useTransition();
  const go = (date: string) => {
    if (date < day.oldest || date > today) return;
    start(() => router.push(date === today ? path : `${path}?day=${date}`, { scroll: false }));
  };
  return (
    <div className={s.dayPicker} aria-busy={busy}>
      <button type="button" onClick={() => go(shift(day.date, -1))} disabled={day.date <= day.oldest} aria-label="Previous day">‹</button>
      <label>
        <span className="sr-only">Day to show</span>
        <input type="date" value={day.date} min={day.oldest} max={today} onChange={(e) => e.target.value && go(e.target.value)} />
      </label>
      <button type="button" onClick={() => go(shift(day.date, 1))} disabled={day.date >= today} aria-label="Next day">›</button>
      {!day.isToday && <button type="button" className={s.dayToday} onClick={() => go(today)}>Today</button>}
    </div>
  );
}
