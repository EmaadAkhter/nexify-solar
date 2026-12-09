import type { Metadata } from "next";
import Link from "next/link";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = {
  title: "For installers and O&M teams",
  description:
    "For rooftop installers, PM Surya Ghar vendors and O&M contractors: one list of sites ranked by money lost, visits only for named faults, and proof for customers.",
  alternates: { canonical: "/installers" },
};

const LEFT = [
  ["One list, ranked by money", "Every site with its verdict, what it is costing per day and what happens next."],
  ["Visits only for named faults", "Dust is cleaned by the robot; cloud needs nothing. A technician goes out for wiring or a new shadow, already knowing which."],
  ["Wiring faults in minutes", "A sudden step with steady sunlight is flagged in under two minutes (target), not at the next bill."],
  ["Evidence you can show the customer", "The four reference layers, the I–V curve and the next-morning recovery check, for every case."],
];
const RIGHT = [
  ["A maintenance plan you can sell", "Monitored cleaning and diagnosis as a yearly service, with the energy recovered on record."],
  ["Works on the panels already installed", "Retrofit: a sensor head on the frame and rails along the row. No inverter brand lock-in."],
  ["Keeps working offline", "Decisions run on the device. Data queues up and uploads when the connection returns."],
  ["Your brand on the screen", "White-label console and control box for partners (planned)."],
];

export default function Installers() {
  return (
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
          <p className={s.kicker}>For installers, PM Surya Ghar vendors and O&amp;M contractors</p>
          <h1>Know which roofs need you before the customer calls.</h1>
          <p className={s.lead}>For teams who look after many small systems with no one on site.</p>
        </div>
      </header>
      <section className={`wrap ${s.section}`} aria-labelledby="gets-title">
        <h2 id="gets-title" className={s.sectionHead}>What your team gets</h2>
        <div className={s.split}>
          {[LEFT, RIGHT].map((col, i) => (
            <ul key={i} className={s.list}>
              {col.map(([b, t]) => <li key={b}><b>{b}</b><span>{t}</span></li>)}
            </ul>
          ))}
        </div>
        <div className={s.ctaRow}>
          <Link href="/pilot" className="btn btn-primary">Request a pilot</Link>
          <Link href="/console" className="btn btn-quiet">Explore the fleet console</Link>
        </div>
      </section>
    </>
  );
}
