"use client";
// The loss river: where today's energy went.
// Bottom band is what the panels made. Stacked on top, the energy the panels
// should have made but didn't, coloured by the cause the dock named; above
// that, what a clear sky would have added (cloud, which is weather, not a fault).
import { useMemo, useRef, useState } from "react";
import { scaleLinear, scaleTime } from "d3-scale";
import { area, curveMonotoneX, line } from "d3-shape";
import type { RiverBucket } from "@/lib/types";
import { kwh, power, time } from "@/lib/format";
import s from "./console.module.css";
import { useFit } from "./useFit";

const LAYERS = [
  { key: "actual", label: "Made", color: "var(--river-actual)" },
  { key: "wiring", label: "Lost to wiring", color: "var(--c-wiring)" },
  { key: "shade", label: "Lost to shade", color: "var(--c-shade)" },
  { key: "dust", label: "Lost to dust", color: "var(--c-dust)" },
  { key: "unexplained", label: "Low, cause unclear", color: "var(--c-unexplained)" },
  { key: "cloud", label: "Cloud (weather)", color: "var(--c-cloud)" },
] as const;
type Key = (typeof LAYERS)[number]["key"];

const WIDE = 960, H = 320;
const M_WIDE = { t: 16, r: 150, b: 30, l: 52 };
const M_NARROW = { t: 16, r: 10, b: 30, l: 40 };

export function LossRiver({ data, totals, unit, tariff }: {
  data: RiverBucket[]; totals: Record<Key, number>; unit: "W" | "kW"; tariff: number;
}) {
  const ref = useRef<SVGSVGElement>(null);
  const [hover, setHover] = useState<number | null>(null);
  // On a phone the chart is drawn at its real width (labels stay 12 px) and the
  // totals move from the right edge into the legend.
  const box = useRef<HTMLElement>(null);
  const fit = useFit(box, WIDE);
  const narrow = fit.width > 0 && fit.width < 600;
  const W = narrow ? Math.max(300, fit.width) : WIDE;
  const M = narrow ? M_NARROW : M_WIDE;

  const { x, y, stacks, expected } = useMemo(() => {
    const t0 = data[0]?.t ?? Date.now(), t1 = data[data.length - 1]?.t ?? Date.now() + 1;
    const max = Math.max(1, ...data.map((d) => LAYERS.reduce((a, l) => a + d[l.key], 0)));
    const x = scaleTime().domain([t0, t1]).range([M.l, W - M.r]);
    const y = scaleLinear().domain([0, max * 1.08]).nice().range([H - M.b, M.t]);
    const stacks = LAYERS.map((l, li) => {
      const lo = (d: RiverBucket) => LAYERS.slice(0, li).reduce((a, k) => a + d[k.key], 0);
      const a = area<RiverBucket>().x((d) => x(d.t)).y0((d) => y(lo(d))).y1((d) => y(lo(d) + d[l.key])).curve(curveMonotoneX);
      return { ...l, d: a(data) ?? "", mid: (d: RiverBucket) => y(lo(d) + d[l.key] / 2) };
    });
    // Expected power = made + all fault layers (everything below cloud).
    const expected = line<RiverBucket>().x((d) => x(d.t))
      .y((d) => y(d.actual + d.wiring + d.shade + d.dust + d.unexplained)).curve(curveMonotoneX)(data) ?? "";
    return { x, y, stacks, expected };
  }, [data, W, M]);

  if (data.length < 2) return <p className={s.empty}>No daylight readings yet today. The river fills in from sunrise.</p>;

  const scale = unit === "kW" ? 1000 : 1;
  const ticks = y.ticks(4);
  const xticks = x.ticks(narrow ? 4 : 6);
  const h = hover != null ? data[hover] : null;

  // Direct labels at the right edge, spread so they never collide.
  const lastD = data[data.length - 1];
  const shown = stacks.filter((l) => totals[l.key] > 0.005 * (totals.actual + 1e-9) || l.key === "actual");
  const labelY = shown.map((l) => l.mid(lastD));
  for (let k = 1; k < labelY.length; k++) labelY[k] = Math.min(labelY[k], labelY[k - 1] - 30);

  function onMove(e: React.PointerEvent) {
    const r = ref.current!.getBoundingClientRect();
    const px = ((e.clientX - r.left) / r.width) * W;
    const t = x.invert(px).getTime();
    let best = 0;
    for (let k = 1; k < data.length; k++) if (Math.abs(data[k].t - t) < Math.abs(data[best].t - t)) best = k;
    setHover(best);
  }

  return (
    <figure className={s.figure} ref={box}>
      <svg ref={ref} viewBox={`0 0 ${W} ${H}`} className={s.svg} onPointerMove={onMove} onPointerLeave={() => setHover(null)}
        role="img" aria-label="Energy made and lost today, by cause">
        {ticks.map((t) => (
          <g key={t}>
            <line x1={M.l} x2={W - M.r} y1={y(t)} y2={y(t)} className={s.grid} />
            <text x={M.l - 8} y={y(t)} className={s.axis} textAnchor="end" dominantBaseline="middle">
              {unit === "kW" ? (t / scale).toFixed(t / scale < 1 ? 1 : 0) : Math.round(t)}
            </text>
          </g>
        ))}
        <text x={M.l - 8} y={M.t - 4} className={s.axis} textAnchor="end">{unit}</text>
        {xticks.map((t) => (
          <text key={+t} x={x(t)} y={H - 8} className={s.axis} textAnchor="middle">{time(+t)}</text>
        ))}
        {stacks.map((l) => <path key={l.key} d={l.d} fill={l.color} stroke="var(--paper-2)" strokeWidth={1} />)}
        <path d={expected} fill="none" stroke="var(--sun)" strokeWidth={2} strokeDasharray="5 4" />
        {!narrow && shown.map((l, k) => (
          <g key={l.key}>
            <line x1={W - M.r + 4} x2={W - M.r + 12} y1={l.mid(lastD)} y2={labelY[k]} stroke={l.color} strokeWidth={2} />
            <text x={W - M.r + 16} y={labelY[k] - 2} className={s.lbl}>{l.label}</text>
            <text x={W - M.r + 16} y={labelY[k] + 13} className={s.lblVal}>
              {kwh(totals[l.key])}{l.key !== "actual" && l.key !== "cloud" && tariff ? ` · ₹${Math.round(totals[l.key] * tariff)}` : ""}
            </text>
          </g>
        ))}
        {h && (
          <g pointerEvents="none">
            <line x1={x(h.t)} x2={x(h.t)} y1={M.t} y2={H - M.b} stroke="var(--ink-2)" strokeWidth={1} />
          </g>
        )}
      </svg>
      {h && (
        <div className={s.tip} style={{ left: `${(x(h.t) / W) * 100}%` }}>
          <strong>{time(h.t)}</strong>
          <span>Made {power(h.actual, unit)}</span>
          <span>Expected {power(h.actual + h.wiring + h.shade + h.dust + h.unexplained, unit)}</span>
          {LAYERS.slice(1).filter((l) => h[l.key] > 0.004 * (h.actual + 1)).map((l) => (
            <span key={l.key}><i style={{ background: l.color }} />{l.label}: {power(h[l.key], unit)}</span>
          ))}
        </div>
      )}
      <figcaption className={s.legend}>
        <span><i style={{ background: "var(--river-actual)" }} />Made{narrow ? <b>{kwh(totals.actual)}</b> : null}</span>
        <span><i className={s.dash} />Expected from today&apos;s sunlight</span>
        {LAYERS.slice(1).map((l) => <span key={l.key}><i style={{ background: l.color }} />{l.label}{narrow && totals[l.key] > 0.005 * (totals.actual + 1e-9) ? <b>{kwh(totals[l.key])}</b> : null}</span>)}
      </figcaption>
    </figure>
  );
}
