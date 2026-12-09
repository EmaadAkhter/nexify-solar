"use client";
import dynamic from "next/dynamic";
import { useEffect, useMemo, useRef, useState } from "react";
import { deviceTier } from "@/lib/device";
import { IvRidge } from "./IvRidge";
import type { IvDay } from "@/lib/types";
import { toGrid } from "./ivGrid";
import s from "./console.module.css";

const IvSurface = dynamic(() => import("./IvSurface"), { ssr: false, loading: () => <div className={s.ivLoading} /> });

const fmtDay = (t: number) => new Intl.DateTimeFormat("en-IN", { day: "numeric", month: "short", timeZone: "Asia/Kolkata" }).format(t);

export function IvHistory({ days }: { days: IvDay[] }) {
  const grid = useMemo(() => toGrid(days), [days]);
  const [sel, setSel] = useState(days.length - 1);
  const [yaw, setYaw] = useState(-0.75);
  const [pitch, setPitch] = useState(0.5);
  const [table, setTable] = useState(false);
  const drag = useRef<{ x: number; y: number; yaw: number; pitch: number } | null>(null);
  // The 3D surface only on machines that can afford it, and only once it is
  // close to the screen; everyone else gets the 2D ridge map.
  const stage = useRef<HTMLDivElement>(null);
  const [three, setThree] = useState(false);
  useEffect(() => {
    if (deviceTier() !== "full" || !stage.current) return;
    const io = new IntersectionObserver(([e]) => { if (e.isIntersecting) { setThree(true); io.disconnect(); } }, { rootMargin: "400px 0px" });
    io.observe(stage.current);
    return () => io.disconnect();
  }, []);

  if (days.length < 2) return <p className={s.muted}>The history fills in after two days of sweeps.</p>;
  const d = days[sel], first = days[0];
  const norm = (x: IvDay) => (x.g > 50 ? (x.pmax * 1000) / x.g : x.pmax);
  const change = (norm(d) / Math.max(norm(first), 1e-6) - 1) * 100;

  return (
    <div className={s.ivWrap}>
      <div
        ref={stage}
        className={s.ivStage}
        data-flat={three ? undefined : ""}
        role="img"
        aria-label={`I–V curves for ${days.length} days, ${fmtDay(first.t)} to ${fmtDay(days[days.length - 1].t)}.${three ? " Drag to turn." : ""}`}
        onPointerDown={(e) => {
          if (!three) return; (e.target as HTMLElement).setPointerCapture?.(e.pointerId); drag.current = { x: e.clientX, y: e.clientY, yaw, pitch }; }}
        onPointerMove={(e) => {
          if (!drag.current) return;
          setYaw(drag.current.yaw + (e.clientX - drag.current.x) * 0.008);
          setPitch(Math.min(1.25, Math.max(0.12, drag.current.pitch + (e.clientY - drag.current.y) * 0.006)));
        }}
        onPointerUp={() => { drag.current = null; }}
        onPointerCancel={() => { drag.current = null; }}
      >
        {three ? <IvSurface grid={grid} selected={sel} yaw={yaw} pitch={pitch} /> : <IvRidge grid={grid} selected={sel} />}
        <span className={s.ivAxis} style={{ left: 14, bottom: 10 }}>volts →</span>
        <span className={s.ivAxis} style={{ right: 14, bottom: 10 }}>older ← days → today</span>
        <span className={s.ivAxis} style={{ left: 14, top: 10 }}>↑ amps (at 1000 W/m²)</span>
        {three && <span className={s.ivAxis} style={{ right: 14, top: 10 }}>Drag to turn</span>}
      </div>

      <div className={s.ivControls}>
        <label className={s.ivSlider}>
          <span>Day</span>
          <input type="range" min={0} max={days.length - 1} value={sel} onChange={(e) => setSel(Number(e.target.value))}
            aria-valuetext={fmtDay(d.t)} />
        </label>
        <dl className={s.ivRead}>
          <div><dt>{fmtDay(d.t)}</dt><dd>highlighted</dd></div>
          <div><dt>{norm(d).toFixed(1)} W</dt><dd>max power, 1000 W/m²</dd></div>
          <div><dt>{(d.ff * 100).toFixed(0)}%</dt><dd>fill factor</dd></div>
          <div><dt>{change >= 0 ? "+" : ""}{change.toFixed(1)}%</dt><dd>vs {fmtDay(first.t)}</dd></div>
        </dl>
        <button className={s.linkBtn} onClick={() => setTable((x) => !x)} aria-expanded={table}>{table ? "Hide" : "Show"} as a table</button>
      </div>
      {table && (
        <table className={s.hw}>
          <thead><tr><th>Day</th><th>Max power at 1000 W/m²</th><th>Fill factor</th><th>Sunlight at sweep</th></tr></thead>
          <tbody>{days.map((x) => <tr key={x.t}><td>{fmtDay(x.t)}</td><td>{norm(x).toFixed(1)} W</td><td>{(x.ff * 100).toFixed(0)}%</td><td>{Math.round(x.g)} W/m²</td></tr>)}</tbody>
        </table>
      )}
    </div>
  );
}
