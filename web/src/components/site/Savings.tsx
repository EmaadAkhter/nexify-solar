"use client";
import { useState } from "react";
import s from "./site.module.css";

const CITIES: [string, number][] = [
  ["Mumbai", 1350], ["Pune", 1450], ["Nagpur", 1500], ["Hyderabad", 1450], ["Ahmedabad", 1550],
  ["Jaipur", 1600], ["Delhi", 1400], ["Kochi", 1300], ["Chennai", 1450], ["Bengaluru", 1400],
];
const SOIL = 0.37;                  // % per day (IIT Gandhinagar)
const NEXIFY_AVG = 2.5;             // % average loss, cleaning at a 5% alert
const ROUTINES = [
  { id: "never", label: "Rarely or never (rain does it)", days: 60 },
  { id: "monthly", label: "About once a month", days: 30 },
  { id: "fortnight", label: "Every two weeks", days: 14 },
  { id: "weekly", label: "Every week", days: 7 },
];

export function Savings() {
  const [kw, setKw] = useState(5);
  const [city, setCity] = useState(1350);
  const [tariff, setTariff] = useState(7);
  const [routine, setRoutine] = useState("monthly");
  const days = ROUTINES.find((r) => r.id === routine)!.days;
  const nowLoss = Math.min(SOIL * days / 2, 15);          // sawtooth average
  const yearly = kw * city;
  const saved = Math.max(0, (nowLoss - NEXIFY_AVG) / 100 * yearly);
  const cleansNow = Math.round(365 / days);
  const cleansNexify = Math.round(365 / (5 / SOIL));
  return (
    <div className={s.calc}>
      <form onSubmit={(e) => e.preventDefault()}>
        <div className={s.field}>
          <label htmlFor="kw">System size: {kw} kW</label>
          <input id="kw" type="range" min={1} max={100} step={1} value={kw} onChange={(e) => setKw(+e.target.value)} />
        </div>
        <div className={s.field}>
          <label htmlFor="city">City</label>
          <select id="city" value={city} onChange={(e) => setCity(+e.target.value)}>
            {CITIES.map(([n, y]) => <option key={n} value={y}>{n} ({y} kWh per kW a year)</option>)}
          </select>
        </div>
        <div className={s.field}>
          <label htmlFor="tariff">Electricity price, ₹ per kWh</label>
          <input id="tariff" type="number" min={1} max={20} step={0.5} value={tariff} onChange={(e) => setTariff(+e.target.value || 0)} />
        </div>
        <div className={s.field}>
          <label htmlFor="routine">How often are the panels cleaned now?</label>
          <select id="routine" value={routine} onChange={(e) => setRoutine(e.target.value)}>
            {ROUTINES.map((r) => <option key={r.id} value={r.id}>{r.label}</option>)}
          </select>
        </div>
      </form>
      <div className={`cell ${s.result}`} aria-live="polite">
        <p>Energy recovered each year</p>
        <div className={s.resultBig}>₹{Math.round(saved * tariff).toLocaleString("en-IN")}</div>
        <div className={s.resultRows}>
          <span>Extra energy</span><span>{Math.round(saved).toLocaleString("en-IN")} kWh</span>
          <span>Average dust loss now</span><span>{nowLoss.toFixed(1)}%</span>
          <span>With Nexify</span><span>about {NEXIFY_AVG}%</span>
          <span>Cleans a year now</span><span>{cleansNow}</span>
          <span>With Nexify, only when it pays</span><span>about {cleansNexify}, under 1 L each</span>
        </div>
        {saved === 0 && <p className={s.resultNote} style={{ color: "#eef1f6" }}>Weekly cleaning already keeps dust loss low. Nexify would save the labour and water, and still catch shade and wiring faults.</p>}
        <p className={s.resultNote}>
          Estimate. Dust at 0.37% a day (IIT Gandhinagar study), averaged over your cleaning cycle; Nexify cleans at a 5% alert,
          for about 2.5% average loss. Shade and wiring faults caught early are not counted here. We measure the real figure in the pilot.
        </p>
      </div>
    </div>
  );
}
