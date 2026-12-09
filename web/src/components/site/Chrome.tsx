import Link from "next/link";
import s from "./site.module.css";

const NAV = [
  { href: "/how-it-works", label: "How it works" },
  { href: "/product", label: "Product" },
  { href: "/installers", label: "For installers" },
  { href: "/savings", label: "Savings" },
  { href: "/about", label: "About" },
];

export function Header() {
  return (
    <header className={s.header}>
      <div className={`wrap ${s.headerIn}`}>
        <Link href="/" className={s.logo}><span className={`cell ${s.logoMark}`} />Nexify</Link>
        <nav className={s.nav} aria-label="Main">
          {NAV.map((n) => <Link key={n.href} href={n.href}>{n.label}</Link>)}
        </nav>
        <div className={s.headerCtas}>
          <Link href="/console" className="btn btn-quiet">Open the console</Link>
          <Link href="/pilot" className="btn btn-primary">Request a pilot</Link>
        </div>
      </div>
    </header>
  );
}

export function Footer() {
  return (
    <footer className={s.footer}>
      <div className={`wrap ${s.footerGrid}`}>
        <div>
          <p style={{ color: "var(--ink)", fontWeight: 600 }}>Nexify</p>
          <p style={{ marginTop: 8, maxWidth: "32em" }}>
            Built by Team Nexify, Rizvi College of Engineering, Mumbai, for the Vishwakarma Awards 2026–27
            (IIT Hyderabad, Sustainable Energy track). Stage 3 prototype.
          </p>
        </div>
        <div>
          <h3>Product</h3>
          {NAV.slice(0, 4).map((n) => <Link key={n.href} href={n.href}>{n.label}</Link>)}
        </div>
        <div>
          <h3>Talk to us</h3>
          <Link href="/pilot">Request a pilot</Link>
          <Link href="/console">Open the console</Link>
          <Link href="/about">Team</Link>
        </div>
      </div>
    </footer>
  );
}
