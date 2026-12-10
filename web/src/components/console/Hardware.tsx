import type { Attachment } from "@/lib/types";
import { ago } from "@/lib/format";
import s from "./console.module.css";

const NAMES: Record<string, string> = {
  ina226: "Panel power monitor (INA226)",
  ads1115: "Reference cells and dust ADC (ADS1115)",
  "ds18b20:0": "Temperature probe 1",
  "ds18b20:1": "Temperature probe 2",
  rtc: "Backup clock (DS3231)",
  box: "Indoor control box",
};

/** What the dock reports is attached to it, from its inventory event. */
export function Hardware({ attachments, boxCheck }: { attachments: Attachment[]; boxCheck?: string | null }) {
  if (!attachments.length) return <p className={s.muted}>The dock has not reported its parts yet. It does at every boot.</p>;
  const order = Object.keys(NAMES);
  const rows = [...attachments].sort((a, b) => (order.indexOf(a.slot) + 99) % 99 - (order.indexOf(b.slot) + 99) % 99);
  return (
    <table className={s.hw}>
      <thead><tr><th>Part</th><th>Serial / address</th><th>State</th><th>Last report</th></tr></thead>
      <tbody>
        {rows.map((a) => {
          const ok = a.status === "ok";
          return (
            <tr key={a.slot}>
              <td>{NAMES[a.slot] ?? a.slot}</td>
              <td className={s.mono}>{a.serial || "—"}{a.slot === "box" && ok && boxCheck ? <span className={s.check}> check code {boxCheck}</span> : null}</td>
              <td><span className={s.hwState} data-ok={ok}>{ok ? "Connected" : a.slot === "box" ? "Not paired" : "Missing"}</span></td>
              <td>{a.last_seen ? ago(Date.parse(a.last_seen)) : "—"}</td>
            </tr>
          );
        })}
      </tbody>
    </table>
  );
}
