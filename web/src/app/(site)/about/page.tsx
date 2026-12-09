import type { Metadata } from "next";
import Link from "next/link";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = {
  title: "Team",
  description:
    "Team Nexify from Rizvi College of Engineering, Mumbai, builds the rooftop solar diagnosis and cleaning dock for the Vishwakarma Awards 2026–27 at IIT Hyderabad.",
  alternates: { canonical: "/about" },
};

const TEAM = [
  { name: "Touheed Shaikh", role: "Team leader, hardware development." },
  { name: "Emaad Ansari", role: "Software and embedded systems." },
  { name: "Abdul Ghani", role: "Research and brainstorming." },
];

export default function About() {
  return (
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
          <p className={s.kicker}>Rizvi College of Engineering, Mumbai</p>
          <h1>Team Nexify</h1>
          <p className={s.lead}>
            Vishwakarma Awards 2026–27, IIT Hyderabad, Sustainable Energy track (Solar &amp; Regenerative Charging
            Infrastructure). Application VK26-IITH-SE-0109.
          </p>
        </div>
      </header>
      <section className={`wrap ${s.section}`} aria-labelledby="team-title">
        <h2 id="team-title" className={s.sectionHead}>The people building it</h2>
        <ul className={s.team}>
          {TEAM.map((m) => (
            <li key={m.name} className={s.member}><h3>{m.name}</h3><p>{m.role}</p></li>
          ))}
        </ul>
        <p className={`muted ${s.more}`}>Faculty mentors: Prof. Ramkumar Maurya and Prof. Vijay Shanker.</p>
        <div className={s.ctaRow}><Link href="/pilot" className="btn btn-primary">Request a pilot</Link></div>
      </section>
    </>
  );
}
