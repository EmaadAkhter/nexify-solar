import type { Metadata } from "next";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = { title: "Product" };

const SPECS: [string, string, string, string][] = [
  ["Panel voltage and current", "INA226, 0–36 V, every 10 s", "Measured on the prototype", "Built"],
  ["Sunlight", "Clean + twin 6 V reference cells on a 16-bit ADC", "Calibrated against clear-sky noon", "Built"],
  ["Dust", "Pulsed 940 nm IR LED + phototransistor under a glass coupon", "Works at night and under cloud", "Built"],
  ["Temperature", "DS18B20 on the panel back and in shade", "±0.5 °C", "Built"],
  ["I–V curve", "2 × 4,700 µF capacitor sweep, ≈130 ms, 150–400 points", "Every 15 minutes in daylight", "Built"],
  ["Fault classes", "Dust, cloud, shade, wiring, sensor fault", "Target ≥ 90% correct; no alerts on cloud", "Target"],
  ["Alert latency", "Wiring fault", "Under 2 minutes", "Target"],
  ["Cleaning", "Dry brush pass, mist only if dust sticks", "Under 1 L of water per clean", "Target"],
  ["Link", "Wi-Fi to the cloud, ESP-NOW to the indoor box", "Keeps working offline; uploads queue up", "Built"],
];

export default function Product() {
  return (
    <div className="wrap">
      <header className={s.pageHead}>
        <h1>A retrofit that bolts onto the panels you already have.</h1>
        <p>Three parts, designed to cost about ₹6,000 for the sensor head in prototype parts, all sourced in India.</p>
      </header>
      <section className={s.section} style={{ paddingTop: 48 }}>
        <div className={s.parts}>
          <div className={`cell ${s.part}`}>
            <h3>Sensor head</h3>
            <p>IP65 box on the panel frame. The reference cells and the dust coupon sit at the panel&apos;s exact tilt, inside the robot&apos;s path, so they are cleaned with the panels.</p>
            <dl><dt>Controller</dt><dd>ESP32</dd><dt>Power</dt><dd>12 V, under 1.5 W average</dd><dt>Enclosure</dt><dd>IP65, UV-stable</dd></dl>
          </div>
          <div className={`cell ${s.part}`}>
            <h3>Rail robot</h3>
            <p>A soft nylon roller on a carriage that rides two aluminium rails. It runs only on command, at dawn or dusk when the glass is cool, and parks at its dock.</p>
            <dl><dt>Drive</dt><dd>Geared motors, rubber wheels</dd><dt>Water</dt><dd>12 V pump, mist only</dd><dt>Safety</dt><dd>End switches, time limit on every move</dd></dl>
          </div>
          <div className={`cell ${s.part}`}>
            <h3>Control box and console</h3>
            <p>A touch screen indoors that shows the verdict and the action, with a Clean now button. The web console adds the history, the I–V curves and the fleet view.</p>
            <dl><dt>Screen</dt><dd>2.8&Prime; touch (prototype)</dd><dt>Link</dt><dd>Direct radio, no router needed</dd></dl>
          </div>
        </div>
      </section>
      <section className={s.section}>
        <div className={s.sectionHead}><h2>Specifications</h2><p>What is built on the prototype today, and what is still a target we are measuring.</p></div>
        <div className={s.tableWrap}>
          <table className={s.table}>
            <thead><tr><th>What</th><th>How</th><th>Performance</th><th>Status</th></tr></thead>
            <tbody>{SPECS.map((r) => <tr key={r[0]}><th scope="row" style={{ color: "var(--ink)" }}>{r[0]}</th><td>{r[1]}</td><td>{r[2]}</td><td><span className={s.status}>{r[3]}</span></td></tr>)}</tbody>
          </table>
        </div>
        <p className="muted small" style={{ marginTop: 14 }}>
          Production path: string data from the inverter (RS-485/Modbus) or an isolated high-voltage front end. The 0–36 V front end is for the prototype panel.
        </p>
      </section>
    </div>
  );
}
