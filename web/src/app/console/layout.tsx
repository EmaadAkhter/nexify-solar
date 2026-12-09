import Link from "next/link";
import type { Metadata } from "next";
import { AutoRefresh } from "@/components/console/AutoRefresh";
import { OrgSwitcher } from "@/components/console/AccountForms";
import { logout } from "./_actions/auth";
import { apiConfigured, liveStreamOn } from "@/lib/api";
import { accountsEnabled, atLeast, currentRole, gateEnabled, signedIn, viewer } from "@/lib/access";
import s from "@/components/console/console.module.css";

export const metadata: Metadata = { title: "Console" };

export default async function ConsoleLayout({ children }: { children: React.ReactNode }) {
  const inside = await signedIn();
  const v = await viewer();
  const role = await currentRole();
  const live = liveStreamOn() && inside;
  return (
    <div className={`console ${s.shell}`}>
      <a href="#console-main" className={s.srOnly}>Skip to content</a>
      <header className={s.bar}>
        <Link href="/" className={s.brand}><span className={`cell ${s.brandMark}`} aria-hidden />Nexify</Link>
        <nav className={s.barNav} aria-label="Console">
          <Link href="/console">Fleet</Link>
          {v && <Link href="/console/team">Team</Link>}
          <Link href="/how-it-works">How it decides</Link>
        </nav>
        <div className={s.barRight}>
          <AutoRefresh live={live} seconds={live ? 20 : 30} />
          {v && v.orgs.length > 1 && v.org && <OrgSwitcher orgs={v.orgs} current={v.org.id} next="/console" />}
          {apiConfigured() && atLeast(role, "admin") && <Link href="/console/add" className={s.addBtn}>Add device</Link>}
          {v ? (
            <div className={s.who}>
              <Link href="/console/account" title={v.user.email}>{v.user.name}</Link>
              <form action={logout}><button type="submit" className={s.linkBtn}>Sign out</button></form>
            </div>
          ) : accountsEnabled() ? (
            <div className={s.who}>
              <Link href="/console/login">Sign in</Link>
              <Link href="/console/signup" className={s.addBtn}>Create account</Link>
            </div>
          ) : gateEnabled() && !inside && <Link href="/console/login">Sign in</Link>}
        </div>
      </header>
      <main className={s.main} id="console-main" tabIndex={-1}>{children}</main>
    </div>
  );
}
