"use client";
// The fleet page, live: rows update in place as docks report (via the
// "nexify:site" window event from AutoRefresh), with search, a cause filter
// and a sort. Filter, sort and search are kept in the URL so a view can be
// shared or bookmarked.
import Link from "next/link";
import { useEffect, useMemo, useRef, useState } from "react";
import type { SiteSummary, Verdict } from "@/lib/types";
import { ACTION, VERDICT, needsAttention } from "@/lib/verdicts";
import { ago, inr, kwh } from "@/lib/format";
import { SITE_EVENT } from "./AutoRefresh";
import s from "./console.module.css";

const CAUSES: { id: string; label: string; test: (x: SiteSummary) => boolean }[] = [
  { id: "all", label: "All", test: () => true },
  { id: "attention", label: "Needs you", test: (x) => needsAttention(x.verdict) },
  { id: "dust", label: "Dust", test: (x) => x.verdict === "dust" },
  { id: "shade", label: "Shade", test: (x) => x.verdict === "shade" },
  { id: "wiring", label: "Wiring", test: (x) => x.verdict === "wiring" },
  { id: "weather", label: "Cloud or dark", test: (x) => x.verdict === "cloud" || x.verdict === "low_light" },
  { id: "unclear", label: "Unclear", test: (x) => (["uncertain", "watching", "ref_fault", "starting"] as Verdict[]).includes(x.verdict) },
  { id: "healthy", label: "Healthy", test: (x) => x.verdict === "healthy" },
  { id: "live", label: "Live devices", test: (x) => x.live },
];

const SORTS: { id: string; label: string; cmp: (a: SiteSummary, b: SiteSummary) => number }[] = [
  { id: "inr", label: "Rupees lost a day", cmp: (a, b) => b.inrLostPerDay - a.inrLostPerDay || b.lossPct - a.lossPct },
  { id: "loss", label: "Loss %", cmp: (a, b) => b.lossPct - a.lossPct },
  { id: "kwh", label: "Energy today", cmp: (a, b) => b.kwhToday - a.kwhToday },
  { id: "seen", label: "Last report", cmp: (a, b) => (b.lastSeen ?? 0) - (a.lastSeen ?? 0) },
  { id: "name", label: "Name", cmp: (a, b) => a.name.localeCompare(b.name) },
];

function readQuery() {
  if (typeof window === "undefined") return { q: "", f: "all", sort: "inr" };
  const u = new URLSearchParams(window.location.search);
  return { q: u.get("q") ?? "", f: u.get("f") ?? "all", sort: u.get("sort") ?? "inr" };
}

export function FleetView({ sites: initial }: { sites: SiteSummary[] }) {
  const [sites, setSites] = useState(initial);
  const [q, setQ] = useState("");
  const [f, setF] = useState("all");
  const [sort, setSort] = useState("inr");
  const [flash, setFlash] = useState<Record<string, number>>({});
  const ready = useRef(false);

  // A server re-render (poll or navigation) brings a fresh list.
  useEffect(() => setSites(initial), [initial]);

  useEffect(() => {
    const v = readQuery();
    setQ(v.q); setF(CAUSES.some((c) => c.id === v.f) ? v.f : "all"); setSort(SORTS.some((x) => x.id === v.sort) ? v.sort : "inr");
    ready.current = true;
  }, []);

  useEffect(() => {
    if (!ready.current) return;
    const u = new URLSearchParams();
    if (q) u.set("q", q);
    if (f !== "all") u.set("f", f);
    if (sort !== "inr") u.set("sort", sort);
    const qs = u.toString();
    window.history.replaceState(null, "", qs ? `?${qs}` : window.location.pathname);
  }, [q, f, sort]);

  useEffect(() => {
    const on = (ev: Event) => {
      const next = (ev as CustomEvent<SiteSummary>).detail;
      setSites((prev) => {
        const i = prev.findIndex((x) => x.id === next.id);
        if (i < 0) return [...prev, next];
        const copy = prev.slice();
        copy[i] = { ...prev[i], ...next };
        return copy;
      });
      setFlash((m) => ({ ...m, [next.id]: Date.now() }));
    };
    window.addEventListener(SITE_EVENT, on);
    return () => window.removeEventListener(SITE_EVENT, on);
  }, []);

  const needle = q.trim().toLowerCase();
  const searched = useMemo(
    () => sites.filter((x) => !needle || `${x.name} ${x.city} ${x.id} ${x.deviceId ?? ""}`.toLowerCase().includes(needle)),
    [sites, needle],
  );
  const cause = CAUSES.find((c) => c.id === f) ?? CAUSES[0];
  const cmp = (SORTS.find((x) => x.id === sort) ?? SORTS[0]).cmp;
  const shown = searched.filter(cause.test).sort(cmp);

  const attention = sites.filter((x) => needsAttention(x.verdict));
  const lost = attention.reduce((a, x) => a + x.inrLostPerDay, 0);
  const dust = sites.filter((x) => x.verdict === "dust" && x.action === "clean_scheduled").length;
  const visits = sites.filter((x) => x.action === "call_installer" || x.action === "check_shade").length;

  const made = sites.reduce((a, x) => a + x.kwhToday, 0);
  const liveN = sites.filter((x) => x.live).length;
  // The fleet's make-up by verdict, worst first, for the cause bar.
  const order = Object.keys(VERDICT) as Verdict[];
  const mix = order
    .map((v) => ({ v, n: sites.filter((x) => x.verdict === v).length }))
    .filter((m) => m.n)
    .sort((a, b) => Number(needsAttention(b.v)) - Number(needsAttention(a.v)) || b.n - a.n);

  return (
    <>
      <div className={s.fleetHead}>
        <p className={s.eyebrow}>Fleet, today</p>
        <h1>{!sites.length ? "No sites yet" : attention.length ? `${attention.length} of ${sites.length} sites need something today` : `All ${sites.length} sites are fine`}</h1>
        {sites.length > 0 && (
          <p className={s.fleetSum}>
            Faults are costing {inr(lost)} a day across the fleet. {dust ? `${dust} dusty site${dust > 1 ? "s" : ""} will be cleaned at dusk, ` : ""}
            {visits ? `${visits} need${visits === 1 ? "s" : ""} a person: a technician visit or a look for new shade.` : "No site needs a visit."}
          </p>
        )}
      </div>

      {sites.length > 0 && (
        <>
          <dl className={s.tiles}>
            <div className={s.tile}><dt>Sites</dt><dd>{sites.length}</dd><dd className={s.tileSub}>{liveN ? `${liveN} live device${liveN > 1 ? "s" : ""}` : "all simulated"}</dd></div>
            <div className={s.tile} data-tone={attention.length ? "alert" : "ok"}><dt>Need you</dt><dd>{attention.length}</dd><dd className={s.tileSub}>{attention.length ? "dust, shade or wiring" : "nothing to do"}</dd></div>
            <div className={s.tile} data-tone={lost >= 1 ? "alert" : "ok"}><dt>Costing</dt><dd>{lost >= 1 ? inr(lost) : "₹0"}</dd><dd className={s.tileSub}>a day, if left</dd></div>
            <div className={s.tile}><dt>Made today</dt><dd>{kwh(made)}</dd><dd className={s.tileSub}>across all sites</dd></div>
          </dl>

          <figure className={s.mix}>
            <div className={s.mixBar} aria-hidden>
              {mix.map((m) => <span key={m.v} style={{ flexGrow: m.n, ["--vc" as string]: VERDICT[m.v].color }} />)}
            </div>
            <figcaption className={s.mixKey}>
              <span className="sr-only">Sites by verdict: </span>
              {mix.map((m, i) => (
                <span key={m.v} style={{ ["--vc" as string]: VERDICT[m.v].color }}>
                  <i aria-hidden />{VERDICT[m.v].short} <b>{m.n}</b>{i < mix.length - 1 && <span className="sr-only">,</span>}
                </span>
              ))}
            </figcaption>
          </figure>
        </>
      )}

      <div className={s.toolbar}>
        <label className={s.search}>
          <span className="sr-only">Search sites</span>
          <input type="search" placeholder="Search by site, city or device" value={q} onChange={(e) => setQ(e.target.value)} />
        </label>
        <label className={s.sortSel}>
          Sort by
          <select value={sort} onChange={(e) => setSort(e.target.value)}>
            {SORTS.map((x) => <option key={x.id} value={x.id}>{x.label}</option>)}
          </select>
        </label>
      </div>
      <div className={s.filters} role="group" aria-label="Filter by cause">
        {CAUSES.map((c) => {
          const n = searched.filter(c.test).length;
          if (!n && c.id !== "all" && c.id !== f) return null;
          return (
            <button key={c.id} aria-pressed={f === c.id} onClick={() => setF(c.id)}>
              {c.label} <span className={s.count}>{n}</span>
            </button>
          );
        })}
      </div>

      <ul className={s.rows} aria-live="polite" aria-relevant="text">
        <li className={`${s.row} ${s.rowsHead}`} aria-hidden>
          <span /><span>Site</span><span>Verdict</span><span className={s.rowNum}>Today</span>
          <span className={s.rowNum}>Costing</span><span>What happens next</span><span />
        </li>
        {shown.map((x) => (
          <li key={x.id}>
            <Link
              href={`/console/${x.id}`}
              className={`${s.row} ${flash[x.id] ? s.flash : ""}`}
              key={flash[x.id] ?? 0}
              style={{ ["--vc" as string]: VERDICT[x.verdict].color }}
            >
              <span className={s.rowMark} />
              <span>
                <span className={s.rowName}>{x.live && <span className={s.liveDot} title="Live device" />}{x.name}</span>
                <span className={s.rowSub} style={{ display: "block" }}>
                  {x.city}, {x.systemKw < 1 ? `${Math.round(x.systemKw * 1000)} W` : `${x.systemKw} kW`}
                  {x.lastSeen ? `, ${x.live ? "" : "simulated, "}seen ${ago(x.lastSeen)}` : x.live ? ", no report yet" : ", demo data"}
                </span>
              </span>
              <span>
                <span className={s.rowVerdict}>{VERDICT[x.verdict].short}</span>
                {x.lossPct >= 1 && needsAttention(x.verdict) && <span className={s.rowSub}> {x.lossPct.toFixed(0)}% low</span>}
              </span>
              <span className={s.rowNum}>{kwh(x.kwhToday)}<small>made</small></span>
              <span className={s.rowNum}>{x.inrLostPerDay >= 1 ? inr(x.inrLostPerDay) : "₹0"}<small>a day</small></span>
              <span className={s.rowAction}>{ACTION[x.action] ?? x.action}</span>
              <span className={s.rowGo} aria-hidden>›</span>
            </Link>
          </li>
        ))}
        {!shown.length && <li className={s.empty}>{!sites.length ? "Sites appear here once a dock is added." : needle ? `No site matches “${q}”.` : "No sites match this filter."}</li>}
      </ul>
    </>
  );
}
