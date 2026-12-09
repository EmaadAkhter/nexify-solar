"use client";
// Console navigation: marks the current page with aria-current.
import Link from "next/link";
import { usePathname } from "next/navigation";
import s from "./console.module.css";

type Item = { href: string; label: string; icon: keyof typeof ICONS };

const ICONS = {
  fleet: <><rect x="3" y="4" width="7" height="7" /><rect x="14" y="4" width="7" height="7" /><rect x="3" y="15" width="7" height="5" /><rect x="14" y="15" width="7" height="5" /></>,
  team: <><circle cx="9" cy="8" r="3.2" /><path d="M3 20c.6-3.4 3-5.4 6-5.4s5.4 2 6 5.4" /><path d="M16 5.2a3 3 0 0 1 0 5.6M18 14.8c1.6.6 2.7 2.2 3 5.2" /></>,
  add: <><rect x="3" y="3" width="18" height="18" /><path d="M12 8v8M8 12h8" /></>,
  firmware: <><rect x="6" y="6" width="12" height="12" /><path d="M9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4" /></>,
  alerts: <><path d="M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15L6 16Z" /><path d="M10 20.5a2 2 0 0 0 4 0" /></>,
  account: <><circle cx="12" cy="8.5" r="3.6" /><path d="M4.5 20.5c1-3.8 4-5.8 7.5-5.8s6.5 2 7.5 5.8" /></>,
  how: <><circle cx="12" cy="12" r="9" /><path d="M9.6 9.4a2.5 2.5 0 1 1 3.4 2.3c-.7.3-1 .8-1 1.5v.6M12 16.8v.2" /></>,
};

export function NavIcon({ name }: { name: keyof typeof ICONS }) {
  return (
    <svg viewBox="0 0 24 24" width="20" height="20" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" strokeLinejoin="round" aria-hidden focusable="false">
      {ICONS[name]}
    </svg>
  );
}

export function ConsoleNav({ team, add, account, firmware, alerts }: { team: boolean; add: boolean; account: boolean; firmware?: boolean; alerts?: boolean }) {
  const path = usePathname();
  const items: Item[] = [
    { href: "/console", label: "Fleet", icon: "fleet" },
    ...(team ? [{ href: "/console/team", label: "Team", icon: "team" } as Item] : []),
    ...(add ? [{ href: "/console/add", label: "Add device", icon: "add" } as Item] : []),
    ...(firmware ? [{ href: "/console/firmware", label: "Firmware", icon: "firmware" } as Item] : []),
    ...(alerts ? [{ href: "/console/alerts", label: "Alerts", icon: "alerts" } as Item] : []),
    ...(account ? [{ href: "/console/account", label: "Account", icon: "account" } as Item] : []),
  ];
  const fleet = (p: string) => p === "/console" || (/^\/console\/[^/]+$/.test(p) && !items.some((i) => i.href === p) && !/^\/console\/(login|signup)$/.test(p));
  return (
    <nav className={s.nav} aria-label="Console">
      <ul>
        {items.map((i) => {
          const on = i.href === "/console" ? fleet(path) : path.startsWith(i.href);
          return (
            <li key={i.href}>
              <Link href={i.href} aria-current={on ? "page" : undefined}><NavIcon name={i.icon} /><span>{i.label}</span></Link>
            </li>
          );
        })}
        <li className={s.navOut}><Link href="/how-it-works"><NavIcon name="how" /><span>How it decides</span></Link></li>
      </ul>
    </nav>
  );
}
