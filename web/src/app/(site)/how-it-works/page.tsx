import type { Metadata } from "next";
import Link from "next/link";
import s from "@/components/site/site.module.css";
import { LayerStepper } from "@/components/site/LayerStepper";

export const metadata: Metadata = {
  title: "How it tells dust from cloud, shade and wiring",
  description:
    "Four reference layers (a clean cell, a dusty twin, an optical dust sensor and sky data) and the I–V curve. Where they agree tells dust from cloud, shade or wiring.",
  alternates: { canonical: "/how-it-works" },
};

const HEAD = ["Situation", "Clean cell", "Twin cell", "Dust sensor", "Sky data", "Main panel", "Verdict and action"];

const TABLE = [
  ["Passing cloud", "Low", "Low", "Clean", "Low", "Low", "Cloud: no action"],
  ["Panels dusty", "Normal", "Low", "Dusty", "Normal", "Low", "Dust: clean at dusk"],
  ["Clean cell dirty or stuck", "Low", "Higher than clean", "Any", "Normal", "PR above 1.05", "Sensor fault: wipe the cell, use sky data meanwhile"],
  ["Wiring or connector fault", "Normal", "Normal", "Clean", "Normal", "Sudden step down", "Electrical: call the installer"],
  ["New shading", "Normal", "Normal", "Clean", "Normal", "Same-time daily drop, I–V step", "Shade: check for an obstruction"],
  ["Sky data wrong", "Normal", "Normal", "Clean", "Off", "Normal", "Forecast miss: ignore sky data that hour"],
];

export default function HowItWorks() {
  return (
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
        <h1>No single sensor is trusted on its own.</h1>
        <p className={s.lead}>
          Four reference layers react to dust and sunlight in different ways. Where they agree and where they disagree is
          what tells dust from cloud, shade, a wiring fault or a dirty sensor.
        </p>
        </div>
      </header>

      <div className="wrap">
      <section className={s.sectionTight} aria-labelledby="layers-title">
        <h2 id="layers-title" className="sr-only">The four reference layers</h2>
        <div className={s.layersGrid}>
          <div className={`cell ${s.layer}`}>
            <h3><span>Layer 1</span>Clean reference cell</h3>
            <p>Measures true sunlight. Kept clean, it says how much the panel should be making.</p>
            <p>If it gets dirty it reads low, so the panel seems to beat it (PR above 1.05). Layers 2 and 4 catch that.</p>
          </div>
          <div className={`cell ${s.layer}`}>
            <h3><span>Layer 2</span>Twin cell</h3>
            <p>Same tilt and exposure as the panel, so it collects the same dust. Twin ÷ clean is the classic soiling-station ratio.</p>
            <p>It re-baselines after every clean.</p>
          </div>
          <div className={`cell ${s.layer}`}>
            <h3><span>Layer 3</span>Optical dust sensor</h3>
            <p>An IR LED shines through a glass coupon; dust scatters light back to a photodiode. It has its own light, so it works at night and under cloud.</p>
          </div>
          <div className={`cell ${s.layer}`}>
            <h3><span>Layer 4</span>Sky data</h3>
            <p>Open-Meteo tilted irradiance over Wi-Fi, and an on-board clear-sky model when offline. Never gets dirty; confirms trends, not 10-second readings.</p>
          </div>
        </div>
      </section>

      <section className={s.section}>
        <div className={s.sectionHead}>
          <h2>Six situations, four witnesses</h2>
          <p>Pick a situation and watch which layers move. The verdict comes from the pattern, never from one reading.</p>
        </div>
        <LayerStepper />
      </section>

      <section className={s.section}>
        <div className={s.sectionHead}>
          <h2>The decision table</h2>
          <p>The firmware runs these rules on the device, so the robot and the alerts keep working when the internet is down.</p>
        </div>
        <div className={s.tableWrap} tabIndex={0} role="region" aria-label="Decision table">
          <table className={`${s.table} ${s.stack}`}>
            <thead><tr>{HEAD.map((h) => <th key={h} scope="col">{h}</th>)}</tr></thead>
            <tbody>{TABLE.map((r) => <tr key={r[0]}>{r.map((c, k) => k === 0 ? <th key={k} scope="row">{c}</th> : <td key={k} data-label={HEAD[k]} className={k === r.length - 1 ? s.stackLast : undefined}>{c}</td>)}</tr>)}</tbody>
          </table>
        </div>
      </section>

      <section className={s.section}>
        <div className={s.split}>
          <div className={s.prose}>
            <h2>Three rules that stop false alarms</h2>
            <p><b>Two-source rule.</b> The panel is blamed only when at least two independent sunlight sources agree the light was normal. Offline with no clock, both dust sensors must agree instead.</p>
            <p><b>Persistence filter.</b> Output has to stay low for 10 minutes, so a passing cloud never triggers anything. A big step with steady sunlight skips the filter, which is how a wiring fault is flagged in under two minutes.</p>
            <p><b>Fail-safe default.</b> When sources disagree the verdict is &ldquo;uncertain&rdquo;. It keeps logging and never starts a clean on one sensor&apos;s word.</p>
          </div>
          <div className={s.prose}>
            <h2>Then it checks itself</h2>
            <p>After every clean, all layers re-baseline and the next morning&apos;s output is compared with expected. If output comes back, the case is logged as dust. If it doesn&apos;t, the cause wasn&apos;t dust: the verdict is revised and the console says so.</p>
            <p>Every case becomes labelled data, so the rules can later be replaced by a learned classifier trained on real roofs.</p>
            <p className={s.more}><Link href="/console">See it on the console</Link></p>
          </div>
        </div>
      </section>
      </div>
    </>
  );
}
