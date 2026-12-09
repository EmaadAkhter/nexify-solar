"use client";
// The sun clock: the sun's arc from 06:00 (left) to 19:00 (right), one ring
// per day, today on the outside. Each cell is the loss against what the
// sunlight should give in that hour (clouds are already excluded). A shadow
// that falls at the same time every day shows up as a spoke; dust shows up as
// rings getting brighter day by day; a wiring fault as a sudden bright ring.
import { useMemo, useRef, useState } from "react";
import { scaleLinear } from "d3-scale";
import { arc } from "d3-shape";
import type { SunClockCell } from "@/lib/types";
import s from "./console.module.css";
import { useFit } from "./useFit";

const W = 520, H = 300, CX = W / 2, CY = 270, R0 = 70, R1 = 238;
const H0 = 6, H1 = 19;

export function SunClock({ cells, dayLabels }: { cells: SunClockCell[]; dayLabels: string[] }) {
  const dayLabel = (d: number) => dayLabels[d + dayLabels.length - 1] ?? "";
  const [hv, setHv] = useState<SunClockCell | null>(null);
  const svgRef = useRef<SVGSVGElement>(null);
  const fit = useFit(svgRef, W, 1.6);
  const days = useMemo(() => Array.from(new Set(cells.map((c) => c.day))).sort((a, b) => a - b), [cells]);
  const ringW = (R1 - R0) / Math.max(1, days.length);
  const color = scaleLinear<string>().domain([0, 4, 20]).range(["#2b2824", "#7a6a4f", "#f5f2eb"]).clamp(true);
  const ang = (h: number) => -Math.PI / 2 + ((h - H0) / (H1 - H0)) * Math.PI;   // d3 arcs: 0 = up
  const mk = arc();

  return (
    <figure className={s.figure}>
      <svg ref={svgRef} viewBox={`0 0 ${W} ${H}`} className={s.svg} style={fit.style} role="img" aria-label="Hourly loss over the last 14 days, drawn on the sun's arc">
        {cells.map((c) => {
          const di = days.indexOf(c.day);
          const d = mk({
            innerRadius: R0 + di * ringW + 0.5, outerRadius: R0 + (di + 1) * ringW - 0.5,
            startAngle: ang(c.hour) + 0.004, endAngle: ang(c.hour + 1) - 0.004,
          }) ?? "";
          return (
            <path key={`${c.day}:${c.hour}`} d={d} transform={`translate(${CX},${CY})`}
              fill={c.loss == null ? "transparent" : color(c.loss)} stroke={c.loss == null ? "var(--line)" : "none"} strokeWidth={0.5}
              onPointerEnter={() => setHv(c)} onPointerLeave={() => setHv(null)} />
          );
        })}
        {[6, 9, 12, 15, 18].map((h) => {
          const a = ang(h) - Math.PI / 2;
          return (
            <text key={h} x={CX + Math.cos(a) * (R1 + 14)} y={CY + Math.sin(a) * (R1 + 14)} className={s.axis}
              textAnchor={h < 12 ? "end" : h > 12 ? "start" : "middle"} dominantBaseline="middle">{String(h).padStart(2, "0")}:00</text>
          );
        })}
      </svg>
      {hv && (
        <div className={s.tip} style={{ left: "50%", top: 8 }}>
          <strong>{dayLabel(hv.day)}, {String(hv.hour).padStart(2, "0")}:00–{String(hv.hour + 1).padStart(2, "0")}:00</strong>
          <span>{hv.loss == null ? "No data" : `${hv.loss.toFixed(1)}% below expected`}</span>
        </div>
      )}
      <figcaption className={s.legend}>
        <span className={s.ramp}><i style={{ background: `linear-gradient(90deg, ${color(0)}, ${color(4)}, ${color(20)})` }} /></span>
        <span>0% → 20%+ below expected, each hour. Inner ring: {dayLabel(-13)}. Outer ring: {dayLabel(0).toLowerCase()}.</span>
      </figcaption>
    </figure>
  );
}
