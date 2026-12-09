"use client";
// The I–V fingerprint: the latest sweep drawn over a clean-panel sweep taken
// at the same sunlight. The shape tells the cause: dust lowers the whole curve
// evenly; shade leaves a step where a bypass diode switches in; a bad
// connector tilts the right-hand edge (more series resistance).
import { useMemo, useRef, useState } from "react";
import { scaleLinear } from "d3-scale";
import { line, curveMonotoneX } from "d3-shape";
import type { Sweep } from "@/lib/types";
import { dayTime } from "@/lib/format";
import s from "./console.module.css";
import { useFit } from "./useFit";

const W = 560, H = 300, M = { t: 18, r: 18, b: 40, l: 48 };

export function IvFingerprint({ sweep, baseline }: { sweep: Sweep | null; baseline: Sweep | null }) {
  const ref = useRef<SVGSVGElement>(null);
  const [hv, setHv] = useState<number | null>(null);
  const fit = useFit(ref, W);
  const geo = useMemo(() => {
    if (!sweep) return null;
    const vmax = Math.max(...sweep.v, ...(baseline?.v ?? [0])) * 1.04;
    const imax = Math.max(...sweep.i, ...(baseline?.i ?? [0])) * 1.1;
    const x = scaleLinear().domain([0, vmax]).range([M.l, W - M.r]);
    const y = scaleLinear().domain([0, imax]).nice().range([H - M.b, M.t]);
    const pts = (sw: Sweep) => sw.v.map((v, k) => [v, sw.i[k]] as [number, number]).sort((a, b) => a[0] - b[0]);
    const ln = line<[number, number]>().x((d) => x(d[0])).y((d) => y(d[1])).curve(curveMonotoneX);
    return { x, y, latest: ln(pts(sweep)) ?? "", base: baseline ? ln(pts(baseline)) ?? "" : "", lp: pts(sweep), bp: baseline ? pts(baseline) : [] };
  }, [sweep, baseline]);

  if (!sweep || !geo) return <p className={s.empty}>No I–V sweep yet. The dock runs one every 15 minutes in daylight.</p>;
  const { x, y } = geo;
  const at = (pts: [number, number][], v: number) => {
    let best = pts[0];
    for (const p of pts) if (Math.abs(p[0] - v) < Math.abs(best[0] - v)) best = p;
    return best;
  };
  const lossPct = sweep.pexp > 0 ? (1 - sweep.pmax / sweep.pexp) * 100 : 0;
  const note = sweep.humps >= 2 ? "Step in the curve: a bypass diode has switched in, so part of the module is shaded."
    : baseline && sweep.rs > baseline.rs * 1.5 ? `Right-hand edge leans over: series resistance ${baseline.rs.toFixed(2)} → ${sweep.rs.toFixed(2)} Ω. Check connectors.`
    : lossPct > 3 ? "Same shape, lower everywhere: an even film, which is what dust does."
    : "Matches the clean curve.";

  function onMove(e: React.PointerEvent) {
    const r = ref.current!.getBoundingClientRect();
    setHv(x.invert(((e.clientX - r.left) / r.width) * W));
  }
  const hp = hv != null ? at(geo.lp, hv) : null;
  const hb = hv != null && geo.bp.length ? at(geo.bp, hv) : null;

  return (
    <figure className={s.figure}>
      <svg ref={ref} viewBox={`0 0 ${W} ${H}`} className={s.svg} style={fit.style} onPointerMove={onMove} onPointerLeave={() => setHv(null)}
        role="img" aria-label="Latest I–V curve against the clean baseline">
        {y.ticks(4).map((t) => (
          <g key={t}>
            <line x1={M.l} x2={W - M.r} y1={y(t)} y2={y(t)} className={s.grid} />
            <text x={M.l - 8} y={y(t)} className={s.axis} textAnchor="end" dominantBaseline="middle">{t}</text>
          </g>
        ))}
        {x.ticks(6).map((t) => (
          <text key={t} x={x(t)} y={H - M.b + 18} className={s.axis} textAnchor="middle">{t}</text>
        ))}
        <text x={W - M.r} y={H - 4} className={s.axis} textAnchor="end">volts</text>
        <text x={M.l - 8} y={M.t - 6} className={s.axis} textAnchor="end">amps</text>
        {geo.base && <path d={geo.base} fill="none" stroke="var(--ink-3)" strokeWidth={2} strokeDasharray="4 4" />}
        <path d={geo.latest} fill="none" stroke="var(--sun)" strokeWidth={2.5} />
        <circle cx={x(sweep.vmp)} cy={y(sweep.imp)} r={5} fill="var(--sun)" stroke="var(--paper-2)" strokeWidth={2} />
        <text x={x(sweep.vmp) - 10} y={y(sweep.imp) + 22} className={s.lblVal} textAnchor="end">
          Max {sweep.pmax.toFixed(sweep.pmax < 50 ? 1 : 0)} W
        </text>
        {hp && (
          <g pointerEvents="none">
            <line x1={x(hp[0])} x2={x(hp[0])} y1={M.t} y2={H - M.b} stroke="var(--ink-2)" />
            <circle cx={x(hp[0])} cy={y(hp[1])} r={4} fill="var(--sun)" />
            {hb && <circle cx={x(hb[0])} cy={y(hb[1])} r={4} fill="var(--ink-3)" />}
          </g>
        )}
      </svg>
      {hp && (
        <div className={s.tip} style={{ left: `${(x(hp[0]) / W) * 100}%` }}>
          <strong>{hp[0].toFixed(1)} V</strong>
          <span>Now {hp[1].toFixed(2)} A</span>
          {hb && <span>Clean {hb[1].toFixed(2)} A</span>}
        </div>
      )}
      <figcaption className={s.legend}>
        <span><i style={{ background: "var(--sun)" }} />Latest, {dayTime(sweep.t)}</span>
        {baseline && <span><i className={s.dashGrey} />Clean baseline</span>}
      </figcaption>
      <p className={s.note}>{note}</p>
    </figure>
  );
}
