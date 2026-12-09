import Link from "next/link";
import type { Metadata } from "next";
import { AutoRefresh } from "@/components/console/AutoRefresh";
import { OrgSwitcher } from "@/components/console/AccountForms";
import { ConsoleNav } from "@/components/console/ConsoleNav";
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
  const initials = v ? v.user.name.split(/\s+/).filter(Boolean).slice(0, 2).map((w) => w[0]!.toUpperCase()).join("") || "?" : "";
  return (
    <div className={`console ${s.shell}`}>
      <a href="#console-main" className={s.srOnly}>Skip to content</a>
      <header className={s.side}>
        <div className={s.sideTop}>
          <Link href="/" className={s.brand}><span className={`cell ${s.brandMark}`} aria-hidden />Nexify<span className={s.brandSub}>Console</span></Link>
          {v?.org && (
            <div className={s.orgBox}>
              <span className={s.orgLabel}>Organisation</span>
              {v.orgs.length > 1 ? <OrgSwitcher orgs={v.orgs} current={v.org.id} next="/console" /> : <b className={s.orgName}>{v.org.name}</b>}
            </div>
          )}
        </div>
        <ConsoleNav team={Boolean(v)} add={apiConfigured() && atLeast(role, "admin")} firmware={apiConfigured() && Boolean(v)} alerts={apiConfigured() && Boolean(v)} account={Boolean(v)} />
        <div className={s.sideFoot}>
          <p className={s.status}><AutoRefresh live={live} seconds={live ? 20 : 30} /></p>
          {v ? (
            <div className={s.who}>
              <span className={s.avatar} aria-hidden>{initials}</span>
              <span className={s.whoText}>
                <Link href="/console/account" title={v.user.email}>{v.user.name}</Link>
                <form action={logout}><button type="submit" className={s.linkBtn}>Sign out</button></form>
              </span>
            </div>
          ) : accountsEnabled() ? (
            <div className={s.whoOut}>
              <Link href="/console/login" className={s.ghostBtn}>Sign in</Link>
              <Link href="/console/signup" className={s.primaryBtn}>Create account</Link>
            </div>
          ) : gateEnabled() && !inside && <div className={s.whoOut}><Link href="/console/login" className={s.ghostBtn}>Sign in</Link></div>}
        </div>
      </header>
      <main className={s.main} id="console-main" tabIndex={-1}>{children}</main>
    </div>
  );
}
