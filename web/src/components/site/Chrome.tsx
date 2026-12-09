"use client";
import Link from "next/link";
import { usePathname } from "next/navigation";
import { useEffect, useRef } from "react";
import s from "./chrome.module.css";

const NAV = [
  { href: "/how-it-works", label: "How it works" },
  { href: "/product", label: "Product" },
  { href: "/installers", label: "For installers" },
  { href: "/savings", label: "Savings" },
  { href: "/about", label: "Team" },
];

function Mark() {
  return <span className={s.mark} aria-hidden />;
}

export function Header() {
  const path = usePathname();
  const menu = useRef<HTMLDetailsElement>(null);
  // Close the small-screen menu after navigating.
  useEffect(() => { if (menu.current) menu.current.open = false; }, [path]);
  // Escape closes it and puts focus back on the button.
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      const m = menu.current;
      if (e.key === "Escape" && m?.open) { m.open = false; m.querySelector("summary")?.focus(); }
    };
    document.addEventListener("keydown", onKey);
    return () => document.removeEventListener("keydown", onKey);
  }, []);
  const links = NAV.map((n) => (
    <Link key={n.href} href={n.href} aria-current={path === n.href ? "page" : undefined}>{n.label}</Link>
  ));
  return (
    <header className={s.header}>
      <div className={`wrap ${s.bar}`}>
        <Link href="/" className={s.logo} aria-label="Nexify, home"><Mark />Nexify</Link>
        <nav className={s.nav} aria-label="Main">{links}</nav>
        <div className={s.ctas}>
          <Link href="/console" className="btn btn-quiet">Demo console</Link>
          <Link href="/pilot" className="btn btn-primary">Plan a pilot</Link>
        </div>
        <details className={s.menu} ref={menu} data-menu>
          <summary aria-label="Menu"><span className={s.burger} aria-hidden /><span className={s.menuLabel}>Menu</span></summary>
          <nav className={s.sheet} aria-label="Main, small screens">
            {links}
            <Link href="/console">Demo console</Link>
            <Link href="/pilot" className="btn btn-primary">Plan a pilot</Link>
          </nav>
        </details>
      </div>
    </header>
  );
}

export function Footer() {
  return (
    <footer className={s.footer}>
      <div className={`wrap ${s.grid}`}>
        <div>
          <p className={s.fLogo}><Mark />Nexify</p>
          <p className={s.fText}>
            Built by Team Nexify, Rizvi College of Engineering, Mumbai, for the Vishwakarma Awards 2026–27
            (IIT Hyderabad, Sustainable Energy track). Stage 3 prototype.
          </p>
        </div>
        <nav aria-label="Footer, product">
          <h2>Product</h2>
          {NAV.slice(0, 4).map((n) => <Link key={n.href} href={n.href}>{n.label}</Link>)}
        </nav>
        <nav aria-label="Footer, contact">
          <h2>Get in touch</h2>
          <Link href="/pilot">Plan a pilot</Link>
          <Link href="/console">Demo console</Link>
          <Link href="/about">Team</Link>
        </nav>
        <p className={s.fBase}>
          <span>© {new Date().getFullYear()} Team Nexify</span>
        </p>
      </div>
    </footer>
  );
}
