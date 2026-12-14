import type { Metadata } from "next";
import { ProductViewer } from "@/components/site/ProductViewer";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = {
  title: "The dock: sensor head, rail robot, control box",
  description:
    "A retrofit dock for the panels already on the roof: an ESP32 sensor head, a rail-mounted brush robot and an indoor control box. Turn it over in 3D and read the specs.",
  alternates: { canonical: "/product" },
};

const SPECS: [string, string, string, "Built" | "Target"][] = [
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
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
          <h1>A retrofit that bolts onto the panels you already have.</h1>
          <p className={s.lead}>Three parts that clamp onto an existing array. The sensor head costs about ₹6,000 in prototype parts, all bought in India.</p>
        </div>
      </header>

      <section className={`wrap ${s.sectionTight}`} aria-labelledby="parts-title">
        <div className={s.partsWrap}>
          <ProductViewer />
          <div>
            <h2 id="parts-title" className="sr-only">The three parts</h2>
            <ol className={s.parts}>
              <li className={`cell ${s.part}`}>
                <h3>Sensor head</h3>
                <p>IP65 box on the panel frame. The reference cells and the dust coupon sit at the panel&rsquo;s exact tilt, inside the robot&rsquo;s path, so they are cleaned with the panels.</p>
                <dl><dt>Controller</dt><dd>ESP32</dd><dt>Power</dt><dd>12 V, under 1.5 W average</dd><dt>Enclosure</dt><dd>IP65, UV-stable</dd></dl>
              </li>
              <li className={`cell ${s.part}`}>
                <h3>Rail robot</h3>
                <p>A soft nylon roller on a carriage that rides two aluminium rails. It runs only on command, at dawn or dusk when the glass is cool, and parks at its dock.</p>
                <dl><dt>Drive</dt><dd>Geared motors, rubber wheels</dd><dt>Water</dt><dd>12 V pump, mist only</dd><dt>Safety</dt><dd>End switches, time limit on every move</dd></dl>
              </li>
              <li className={`cell ${s.part}`}>
                <h3>Control box and console</h3>
                <p>A screen indoors with the verdict, the action and a Clean now button. The web console adds the history, the I–V curves and the fleet view.</p>
                <dl><dt>Screen</dt><dd>2.8&Prime; display, two buttons (prototype)</dd><dt>Link</dt><dd>Direct radio, no router needed</dd></dl>
              </li>
            </ol>
          </div>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-labelledby="specs-title">
        <div className={s.sectionHead}><h2 id="specs-title">Specifications</h2><p>What is built on the prototype today, and what is still a target we are measuring.</p></div>
        <div className={s.tableWrap} tabIndex={0} role="region" aria-label="Specifications">
          <table className={`${s.table} ${s.stack}`}>
            <thead><tr><th scope="col">What</th><th scope="col">How</th><th scope="col">Performance</th><th scope="col">Status</th></tr></thead>
            <tbody>{SPECS.map((r) => <tr key={r[0]}><th scope="row">{r[0]}</th><td data-label="How">{r[1]}</td><td data-label="Performance">{r[2]}</td><td data-label="Status" className={s.stackTag}><span className={s.status} data-s={r[3]}>{r[3]}</span></td></tr>)}</tbody>
          </table>
        </div>
        <p className={s.tableNote}>
          Production path: string data from the inverter (RS-485/Modbus) or an isolated high-voltage front end. The 0–36 V front end is for the prototype panel.
        </p>
      </section>
    </>
  );
}
