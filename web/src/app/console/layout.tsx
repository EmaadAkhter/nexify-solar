import Link from "next/link";
import type { Metadata } from "next";
import { AutoRefresh } from "@/components/console/AutoRefresh";
import { apiConfigured, liveStreamOn } from "@/lib/api";
import { gateEnabled, signedIn } from "@/lib/access";
import s from "@/components/console/console.module.css";

export const metadata: Metadata = { title: "Console" };

export default async function ConsoleLayout({ children }: { children: React.ReactNode }) {
  const inside = await signedIn();
  const live = liveStreamOn() && inside;
  return (
    <div className={`console ${s.shell}`}>
      <header className={s.bar}>
        <Link href="/" className={s.brand}><span className={`cell ${s.brandMark}`} />Nexify</Link>
        <nav className={s.barNav} aria-label="Console">
          <Link href="/console">Fleet</Link>
          <Link href="/how-it-works">How it decides</Link>
        </nav>
        <div className={s.barRight}>
          <AutoRefresh live={live} seconds={live ? 20 : 30} />
          {apiConfigured() && (inside ? <Link href="/console/add" className={s.addBtn}>Add device</Link>
            : gateEnabled() && <Link href="/console/login">Sign in</Link>)}
        </div>
      </header>
      <main className={s.main}>{children}</main>
    </div>
  );
}
