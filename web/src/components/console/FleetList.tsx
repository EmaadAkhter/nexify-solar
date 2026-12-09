"use client";
import Link from "next/link";
import { useState } from "react";
import type { SiteSummary } from "@/lib/types";
import { ACTION, VERDICT, needsAttention } from "@/lib/verdicts";
import { ago, inr, kwh } from "@/lib/format";
import s from "./console.module.css";

const FILTERS = [
  { id: "attention", label: "Needs you" },
  { id: "all", label: "All sites" },
  { id: "dust", label: "Dust" },
  { id: "faults", label: "Shade and wiring" },
  { id: "live", label: "Live devices" },
] as const;

export function FleetList({ sites }: { sites: SiteSummary[] }) {
  const [f, setF] = useState<(typeof FILTERS)[number]["id"]>("all");
  const shown = sites
    .filter((x) => f === "all" || (f === "attention" && needsAttention(x.verdict)) || (f === "dust" && x.verdict === "dust")
      || (f === "faults" && (x.verdict === "shade" || x.verdict === "wiring")) || (f === "live" && x.live))
    .sort((a, b) => Number(b.live) - Number(a.live) || b.inrLostPerDay - a.inrLostPerDay || b.lossPct - a.lossPct);
  return (
    <>
      <div className={s.filters} role="group" aria-label="Filter sites">
        {FILTERS.map((x) => (
          <button key={x.id} aria-pressed={f === x.id} onClick={() => setF(x.id)}>{x.label}</button>
        ))}
      </div>
      <ul className={s.rows} style={{ marginTop: 18 }}>
        <li className={`${s.row} ${s.rowsHead}`} aria-hidden>
          <span /><span>Site</span><span>Verdict</span><span className={s.rowNum}>Today</span>
          <span className={s.rowNum}>Costing</span><span>What happens next</span>
        </li>
        {shown.map((x) => (
          <li key={x.id}>
            <Link href={`/console/${x.id}`} className={s.row} style={{ ["--vc" as string]: VERDICT[x.verdict].color }}>
              <span className={s.rowMark} />
              <span>
                <span className={s.rowName}>{x.live && <span className={s.liveDot} title="Live device" />}{x.name}</span>
                <span className={s.rowSub} style={{ display: "block" }}>
                  {x.city}, {x.systemKw < 1 ? `${Math.round(x.systemKw * 1000)} W` : `${x.systemKw} kW`}{x.live ? `, seen ${ago(x.lastSeen)}` : ", demo data"}
                </span>
              </span>
              <span>
                <span className={s.rowVerdict}>{VERDICT[x.verdict].short}</span>
                {x.lossPct >= 1 && needsAttention(x.verdict) && <span className={s.rowSub}> {x.lossPct.toFixed(0)}% low</span>}
              </span>
              <span className={s.rowNum}>{kwh(x.kwhToday)}<small>made</small></span>
              <span className={s.rowNum}>{x.inrLostPerDay >= 1 ? inr(x.inrLostPerDay) : "₹0"}<small>a day</small></span>
              <span className={s.rowAction}>{ACTION[x.action]}</span>
            </Link>
          </li>
        ))}
        {!shown.length && <li className={s.empty}>No sites match this filter.</li>}
      </ul>
    </>
  );
}
