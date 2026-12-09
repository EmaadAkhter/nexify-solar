import Link from "next/link";
import type { Metadata } from "next";
import { AutoRefresh } from "@/components/console/AutoRefresh";
import s from "@/components/console/console.module.css";

export const metadata: Metadata = { title: "Console" };

export default function ConsoleLayout({ children }: { children: React.ReactNode }) {
  return (
    <div className={`console ${s.shell}`}>
      <header className={s.bar}>
        <Link href="/" className={s.brand}><span className={`cell ${s.brandMark}`} />Nexify</Link>
        <nav className={s.barNav} aria-label="Console">
          <Link href="/console">Fleet</Link>
          <Link href="/how-it-works">How it decides</Link>
        </nav>
        <div className={s.barRight}><AutoRefresh /></div>
      </header>
      <main className={s.main}>{children}</main>
    </div>
  );
}
