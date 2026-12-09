"use client";
import { useRouter } from "next/navigation";
import { useEffect, useState } from "react";

/** Re-fetch the server data every `seconds` (the dock reports every 10 s). */
export function AutoRefresh({ seconds = 20 }: { seconds?: number }) {
  const router = useRouter();
  const [at, setAt] = useState<string>("");
  useEffect(() => {
    const tick = () => setAt(new Intl.DateTimeFormat("en-IN", { hour: "2-digit", minute: "2-digit", second: "2-digit", hour12: false, timeZone: "Asia/Kolkata" }).format(new Date()));
    tick();
    const id = setInterval(() => { router.refresh(); tick(); }, seconds * 1000);
    return () => clearInterval(id);
  }, [router, seconds]);
  return <span aria-live="off">Updated {at} IST</span>;
}
