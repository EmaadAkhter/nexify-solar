import type { Metadata } from "next";
import Link from "next/link";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = { title: "For installers" };

export default function Installers() {
  return (
    <div className="wrap">
      <header className={s.pageHead}>
        <h1>Know which roofs need you before the customer calls.</h1>
        <p>For rooftop installers, PM Surya Ghar vendors and O&amp;M contractors who look after many small systems with no one on site.</p>
      </header>
      <section className={s.section} style={{ paddingTop: 48 }}>
        <div className={s.split} style={{ alignItems: "start" }}>
          <ul className={s.list} style={{ marginTop: 0 }}>
            <li><b>One list, ranked by money</b><span>Every site with its verdict, what it is costing per day and what happens next.</span></li>
            <li><b>Visits only for named faults</b><span>Dust is cleaned by the robot; cloud needs nothing. A technician goes out for wiring or a new shadow, already knowing which.</span></li>
            <li><b>Wiring faults in minutes</b><span>A sudden step with steady sunlight is flagged in under two minutes (target), not at the next bill.</span></li>
            <li><b>Evidence you can show the customer</b><span>The four reference layers, the I–V curve and the next-morning recovery check, for every case.</span></li>
          </ul>
          <ul className={s.list} style={{ marginTop: 0 }}>
            <li><b>A maintenance plan you can sell</b><span>Monitored cleaning and diagnosis as a yearly service, with the energy recovered on record.</span></li>
            <li><b>Works on the panels already installed</b><span>Retrofit: a sensor head on the frame and rails along the row. No inverter brand lock-in.</span></li>
            <li><b>Keeps working offline</b><span>Decisions run on the device. Data queues up and uploads when the connection returns.</span></li>
            <li><b>Your brand on the screen</b><span>White-label console and control box for partners (planned).</span></li>
          </ul>
        </div>
        <div className={s.heroCtas} style={{ marginTop: 40 }}>
          <Link href="/console" className="btn btn-quiet">Explore the fleet console</Link>
          <Link href="/pilot" className="btn btn-primary">Request a pilot</Link>
        </div>
      </section>
    </div>
  );
}
