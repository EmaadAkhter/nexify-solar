"use client";
// The cleaning robot on its rail, seen from above.
import type { RobotState } from "@/lib/types";
import { ROBOT } from "@/lib/verdicts";
import { time } from "@/lib/format";
import s from "./console.module.css";

const W = 520, H = 150;

export function RobotRail({ state, progress, nextCleanAt }: { state: RobotState; progress: number; nextCleanAt: number | null }) {
  const x0 = 70, x1 = 490;
  const moving = !["docked", "fault", "checking"].includes(state);
  const out = state === "dry_out" || state === "mist_out";
  // Progress through a run: out legs 0→1, back legs 1→0.
  const legPos = state === "dry_out" ? (progress - 5) / 25 : state === "dry_back" ? 1 - (progress - 30) / 25
    : state === "mist_out" ? (progress - 60) / 20 : state === "mist_back" ? 1 - (progress - 80) / 20 : 0;
  const pos = moving ? Math.max(0.05, Math.min(0.95, legPos || 0.5)) : 0;
  const cx = x0 + 12 + pos * (x1 - x0 - 24);
  const panels = 5;
  return (
    <figure className={s.figure}>
      <svg viewBox={`0 0 ${W} ${H}`} className={s.svg} role="img" aria-label={`Robot: ${ROBOT[state]}`}>
        <rect x={20} y={28} width={40} height={94} fill="var(--paper-3)" />
        <text x={40} y={140} className={s.axis} textAnchor="middle">dock</text>
        {Array.from({ length: panels }).map((_, k) => {
          const w = (x1 - x0) / panels;
          return <rect key={k} x={x0 + k * w + 2} y={38} width={w - 4} height={74} className="busbars" fill="var(--cell-fill)" />;
        })}
        <line x1={x0 - 6} x2={x1 + 6} y1={34} y2={34} stroke="var(--busbar)" strokeWidth={3} />
        <line x1={x0 - 6} x2={x1 + 6} y1={116} y2={116} stroke="var(--busbar)" strokeWidth={3} />
        <g className={moving ? s.carriageMove : undefined} style={{ transform: `translateX(${cx}px)` }}>
          <rect x={-8} y={24} width={16} height={102} rx={2} fill={state === "fault" ? "var(--c-wiring)" : "var(--sun)"} />
          {moving && <path d={out ? "M 14 75 l -8 -7 v 14 z" : "M -14 75 l 8 -7 v 14 z"} fill="var(--ink)" />}
          {state === "mist_out" && [0, 1, 2, 3].map((k) => <circle key={k} cx={16 + k * 8} cy={46 + (k % 2) * 56} r={2.5} fill="var(--c-cloud)" />)}
        </g>
      </svg>
      <figcaption className={s.robotText}>
        <strong>{ROBOT[state]}</strong>
        <span className="muted">
          {state === "docked" && nextCleanAt ? `Next clean ${time(nextCleanAt)}, in the dusk window` :
            state === "docked" ? "No clean planned" : state === "fault" ? "A limit switch or the carriage needs a look" : `Run ${progress}% done`}
        </span>
      </figcaption>
    </figure>
  );
}
