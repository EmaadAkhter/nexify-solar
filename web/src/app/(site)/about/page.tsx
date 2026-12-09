import type { Metadata } from "next";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = { title: "About" };

export default function About() {
  return (
    <div className="wrap">
      <header className={s.pageHead}>
        <h1>Team Nexify</h1>
        <p>Rizvi College of Engineering, Mumbai. Vishwakarma Awards 2026–27, IIT Hyderabad, Sustainable Energy track (Solar &amp; Regenerative Charging Infrastructure). Application VK26-IITH-SE-0109.</p>
      </header>
      <section className={s.section} style={{ paddingTop: 48 }}>
        <div className={s.parts}>
          <div className={`cell ${s.part}`}><h3>Touheed Shaikh</h3><p>Team leader, hardware development.</p></div>
          <div className={`cell ${s.part}`}><h3>Emaad Ansari</h3><p>Software and embedded systems.</p></div>
          <div className={`cell ${s.part}`}><h3>Abdul Ghani</h3><p>Research and brainstorming.</p></div>
        </div>
        <p className="muted" style={{ marginTop: 28 }}>Faculty mentors: Prof. Ramkumar Maurya and Prof. Vijay Shanker.</p>
      </section>
    </div>
  );
}
