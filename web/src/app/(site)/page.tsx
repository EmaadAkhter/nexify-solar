import Link from "next/link";
import { CauseExplorer } from "@/components/site/CauseExplorer";
import s from "@/components/site/site.module.css";

export default function Home() {
  return (
    <>
      <section className={`wrap ${s.hero}`}>
        <div className={s.heroGrid}>
          <div>
            <h1>Your panels made less today. Nexify tells you why.</h1>
            <p className={s.heroLead}>
              A small sensor head checks every rooftop against four independent sunlight and dust references, names the
              cause of lost output (dust, shade, wiring or just cloud) and sends a rail robot to clean when dust is the cause.
            </p>
            <div className={s.heroCtas}>
              <Link href="/pilot" className="btn btn-primary">Request a pilot</Link>
              <Link href="/console" className="btn btn-quiet">See the live console</Link>
            </div>
            <p className={s.heroNote}>For rooftop installers, PM Surya Ghar vendors, housing societies and O&amp;M teams in India.</p>
          </div>
          <CauseExplorer />
        </div>
      </section>

      <section className={`wrap ${s.section}`}>
        <div className={s.sectionHead}>
          <h2>A smaller number is not a diagnosis.</h2>
          <p>Owners see that output fell, never why. So panels get cleaned on a calendar or not at all, and faults sit unfixed until the next bill.</p>
        </div>
        <div className={s.stats}>
          <div className={s.stat}>
            <div className={s.statNum}>0.37%</div>
            <p className={s.statText}>of output lost to dust every day a panel goes uncleaned.</p>
            <p className={s.statSrc}>Valerino et al., Solar Energy (2020), IIT Gandhinagar. Published.</p>
          </div>
          <div className={s.stat}>
            <div className={s.statNum}>41.9 lakh</div>
            <p className={s.statText}>rooftop systems installed under PM Surya Ghar, most with nobody watching them.</p>
            <p className={s.statSrc}>MNRE to Rajya Sabha, 5 Aug 2026. Published.</p>
          </div>
          <div className={s.stat}>
            <div className={s.statNum}>237–315 kWh</div>
            <p className={s.statText}>a year lost by an average 3.55 kW home, even with monthly cleaning.</p>
            <p className={s.statSrc}>Our estimate: 5.5% average soiling × 1,200–1,600 kWh per kW. To be measured in Stage 3.</p>
          </div>
        </div>
      </section>

      <section className={`wrap ${s.section}`}>
        <div className={s.sectionHead}>
          <h2>Every ten seconds: sense, diagnose, decide, act.</h2>
          <p>The system keeps asking one question: how much power should this roof be making right now? It acts only when the answer is clearly different and it knows why.</p>
        </div>
        <ol className={s.steps}>
          <li className={s.step}><h3>Sense</h3><p>Panel volts and amps, a clean and a dusty reference cell, an optical dust sensor, temperatures and sky data.</p></li>
          <li className={s.step}><h3>Diagnose</h3><p>Measured power against expected. Every 15 minutes a capacitor I–V sweep shows the curve&apos;s shape.</p></li>
          <li className={s.step}><h3>Decide</h3><p>Dust, cloud, shade, wiring or a dirty sensor. When sources disagree the verdict is &ldquo;uncertain&rdquo;, never a guess.</p></li>
          <li className={s.step}><h3>Act</h3><p>Dust: the robot cleans at dusk, dry first. Shade or wiring: the right person is told. Cloud: nothing.</p></li>
        </ol>
        <p style={{ marginTop: 24 }}><Link href="/how-it-works">How it decides, layer by layer</Link></p>
      </section>

      <section className={`wrap ${s.section}`}>
        <div className={s.split}>
          <div>
            <h2>Built for the people who look after hundreds of roofs.</h2>
            <ul className={s.list}>
              <li><b>A triage list, not a wall of graphs</b><span>Sites ranked by rupees lost per day, each with the cause and the next step.</span></li>
              <li><b>Fewer wasted truck rolls</b><span>Send a technician for a named fault. Dust and cloud never need a visit.</span></li>
              <li><b>Proof that the clean worked</b><span>Every cleaning is checked the next morning. If output doesn&apos;t come back, the verdict is revised.</span></li>
              <li><b>Service revenue</b><span>Sell monitored maintenance with numbers your customer can see.</span></li>
            </ul>
            <p style={{ marginTop: 24 }}><Link href="/installers">What it means for installers</Link></p>
          </div>
          <FleetPreview />
        </div>
      </section>

      <section className={`wrap ${s.section}`}>
        <div className={s.sectionHead}><h2>Three parts, no owner effort.</h2></div>
        <div className={s.parts}>
          <div className={`cell ${s.part}`}>
            <h3>Sensor head</h3>
            <p>On the panel frame, at the panel&apos;s exact tilt. Reference cells, dust sensor, temperature and the I–V tracer.</p>
          </div>
          <div className={`cell ${s.part}`}>
            <h3>Rail robot</h3>
            <p>A soft brush carriage that lives on the rails and cleans only when told to: dry pass first, a mist only if dust sticks.</p>
          </div>
          <div className={`cell ${s.part}`}>
            <h3>Control box and console</h3>
            <p>A wall screen that shows the verdict and the action, and a web console for installers and O&amp;M teams.</p>
          </div>
        </div>
        <p style={{ marginTop: 24 }}><Link href="/product">Specs and hardware</Link></p>
      </section>

      <section className={`wrap ${s.section}`}>
        <p className={s.honest}>
          Where we are: a working Stage 3 prototype on a 25 W panel at Rizvi College, Mumbai. Figures marked as estimates or
          targets are design values we are measuring now. We are looking for installers and housing societies to run field pilots.
        </p>
      </section>

      <section className={s.band}>
        <div className={`wrap ${s.bandIn}`}>
          <div>
            <h2>Put Nexify on ten of your roofs.</h2>
            <p>Tell us about your sites. We&apos;ll come back with a pilot plan and what it would cost.</p>
          </div>
          <Link href="/pilot" className="btn btn-primary">Request a pilot</Link>
        </div>
      </section>
    </>
  );
}

function FleetPreview() {
  const rows = [
    { name: "Vidarbha Cold Store", v: "Wiring", c: "var(--c-wiring)", inr: "₹109", next: "Technician visit" },
    { name: "Indus Logistics", v: "Dust", c: "var(--c-dust)", inr: "₹37", next: "Robot cleaning now" },
    { name: "Aarohi Residency", v: "Dust", c: "var(--c-dust)", inr: "₹18", next: "Cleans at 18:06" },
    { name: "Kothari house", v: "Shade", c: "var(--c-shade)", inr: "₹7", next: "Check for a new shadow" },
    { name: "Greenfield School", v: "Cloud", c: "var(--c-cloud)", inr: "₹0", next: "Nothing to do" },
  ];
  return (
    <div className={`console cell`} style={{ background: "var(--paper)", color: "var(--ink)", padding: "22px 24px", ["--chamfer" as string]: "16px" }}>
      <p style={{ fontSize: 14, color: "var(--ink-2)" }}>Console, fleet view (demo data)</p>
      <p style={{ fontSize: 22, fontWeight: 650, fontStretch: "125%", margin: "6px 0 14px" }}>4 of 10 sites need something today</p>
      <table className={s.table} style={{ color: "var(--ink)" }}>
        <tbody>
          {rows.map((r) => (
            <tr key={r.name}>
              <td style={{ borderColor: "var(--line)" }}>{r.name}</td>
              <td style={{ borderColor: "var(--line)", color: r.c, fontWeight: 600 }}>{r.v}</td>
              <td style={{ borderColor: "var(--line)", textAlign: "right", fontWeight: 600 }}>{r.inr}</td>
              <td style={{ borderColor: "var(--line)", color: "var(--ink-2)" }}>{r.next}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}
