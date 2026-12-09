"use client";
// The 2D stand-in for the 3D I–V history, for phones and slower machines:
// each day's sweep as one line, stacked back to front like a ridge map, the
// chosen day drawn in amber. Same data, a few kilobytes of SVG.
import { useMemo, useRef } from "react";
import { NV, type Grid } from "./ivGrid";
import { useFit } from "./useFit";
import s from "./console.module.css";

const W = 560, H = 340, M = { t: 40, r: 16, b: 36, l: 16 };

export function IvRidge({ grid, selected }: { grid: Grid; selected: number }) {
  const ref = useRef<SVGSVGElement>(null);
  const fit = useFit(ref, W, 1.6);
  const n = grid.rows.length;
  const paths = useMemo(() => {
    // Oldest at the back (top, shifted right), today at the front.
    const dx = 90 / Math.max(1, n - 1), dy = 120 / Math.max(1, n - 1);
    const pw = W - M.l - M.r - 90, ph = H - M.t - M.b - 120;
    return grid.rows.map((row, t) => {
      const back = n - 1 - t;
      const x0 = M.l + back * dx, y0 = H - M.b - back * dy;
      const pts = row.map((i, k) => `${(x0 + (k / (NV - 1)) * pw).toFixed(1)},${(y0 - (i / grid.imax) * ph).toFixed(1)}`);
      const line = `M${pts.join("L")}`;
      const fill = `${line}L${(x0 + pw).toFixed(1)},${y0}L${x0},${y0}Z`;
      return { line, fill };
    });
  }, [grid, n]);

  return (
    <svg ref={ref} viewBox={`0 0 ${W} ${H}`} className={s.ridge} style={fit.style} aria-hidden>
      {paths.map((p, t) => (
        <g key={t}>
          <path d={p.fill} fill="#181613" />
          <path d={p.line} fill="none" stroke={t === selected ? "#f5b83a" : "#6d6251"} strokeWidth={t === selected ? 2.5 : 1.2} />
        </g>
      ))}
    </svg>
  );
}
