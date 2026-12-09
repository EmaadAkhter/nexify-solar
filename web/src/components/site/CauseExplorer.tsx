"use client";
// "Same dip, four causes": the inverter app shows the same number every
// time; Nexify's four reference layers tell them apart. Illustrative values,
// taken from the decision table in the Stage 2 submission.
import { useState } from "react";
import s from "./site.module.css";

const CASES = {
  dust: {
    label: "Dust",
    verdict: "Dusty panels", color: "#f0b840",
    action: "Robot cleans at dusk, dry first. Recovery checked tomorrow.",
    layers: [["Clean cell", "842 W/m², normal"], ["Twin cell", "91% of clean: dust"], ["Dust sensor", "+34%: dust"], ["Sky data", "860 W/m²: agrees"]],
  },
  cloud: {
    label: "Cloud",
    verdict: "Cloudy, not faulty", color: "#7fb4f0",
    action: "Output followed the sunlight down. Nothing to do.",
    layers: [["Clean cell", "520 W/m², low"], ["Twin cell", "same as clean"], ["Dust sensor", "glass clean"], ["Sky data", "540 W/m²: cloud"]],
  },
  wiring: {
    label: "Loose connector",
    verdict: "Wiring fault", color: "#ff8a7a",
    action: "Dropped in one step at 10:40. Send a technician to check connectors.",
    layers: [["Clean cell", "842 W/m², normal"], ["Twin cell", "same as clean"], ["Dust sensor", "glass clean"], ["I–V curve", "resistance up 3×"]],
  },
  shade: {
    label: "New shadow",
    verdict: "A new shadow", color: "#b8a8ff",
    action: "Same hour every afternoon. Look for a new obstruction.",
    layers: [["Clean cell", "842 W/m², normal"], ["Twin cell", "same as clean"], ["Dust sensor", "glass clean"], ["I–V curve", "bypass-diode step"]],
  },
} as const;
type K = keyof typeof CASES;

export function CauseExplorer() {
  const [k, setK] = useState<K>("dust");
  const c = CASES[k];
  return (
    <div className={s.explorer}>
      <div className={s.exTabs} role="group" aria-label="Pick what really happened">
        {(Object.keys(CASES) as K[]).map((key) => (
          <button key={key} aria-pressed={k === key} onClick={() => setK(key)}>{CASES[key].label}</button>
        ))}
      </div>
      <div className={s.exRow}>
        <div className={s.exCol}>
          <h3>What a generation app shows</h3>
          <div className={s.appView}>
            <div className={s.appBig}>3.1 kWh</div>
            <div className={s.appSub}>today, 9.7% lower than last week</div>
            <svg viewBox="0 0 200 70" style={{ marginTop: 10 }} aria-hidden>
              <path d="M0 66 C 30 60, 50 18, 100 12 S 170 60, 200 66" fill="none" stroke="#a7b2c5" strokeWidth="2" strokeDasharray="4 4" />
              <path d="M0 66 C 30 62, 50 26, 100 21 S 170 61, 200 66" fill="none" stroke="#1c3478" strokeWidth="2.5" />
            </svg>
            <p className={s.appQ}>Dust? A cloudy week? A loose connector? It looks the same every time.</p>
          </div>
        </div>
        <div className={s.exCol}>
          <h3>What Nexify tells you</h3>
          <div className={s.nxView} aria-live="polite">
            <div className={s.nxVerdict} style={{ color: c.color }}>{c.verdict}</div>
            <p className={s.nxAction}>{c.action}</p>
            <ul className={s.layers}>
              {c.layers.map(([a, b]) => <li key={a}><span>{a}</span><b>{b}</b></li>)}
            </ul>
          </div>
        </div>
      </div>
      <p className={s.exFoot}>Pick a cause above. The app&apos;s number never changes; the evidence does.</p>
    </div>
  );
}
