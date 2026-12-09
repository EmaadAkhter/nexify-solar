// Shared by the 3D I–V surface and its 2D stand-in. Kept apart from IvSurface so
// importing it never pulls three.js into the page.
import type { IvDay } from "@/lib/types";

export const NV = 48;

export interface Grid { rows: number[][]; vmax: number; imax: number; pmax: number }

/** Resample every sweep onto one voltage grid, current scaled to 1000 W/m². */
export function toGrid(days: IvDay[]): Grid {
  const vmax = Math.max(...days.map((d) => Math.max(...d.v, 0)), 1);
  const rows = days.map((d) => {
    const k = d.g > 50 ? 1000 / d.g : 1;
    const out: number[] = [];
    for (let n = 0; n < NV; n++) {
      const v = (n / (NV - 1)) * vmax;
      let j = d.v.findIndex((x) => x >= v);
      let cur = 0;
      if (j === 0) cur = d.i[0];
      else if (j > 0) { const t = (v - d.v[j - 1]) / (d.v[j] - d.v[j - 1] || 1); cur = d.i[j - 1] + t * (d.i[j] - d.i[j - 1]); }
      out.push(Math.max(0, cur * k));
    }
    return out;
  });
  const imax = Math.max(...rows.flat(), 0.01);
  let pmax = 0.01;
  rows.forEach((r) => r.forEach((i, n) => { pmax = Math.max(pmax, i * (n / (NV - 1)) * vmax); }));
  return { rows, vmax, imax, pmax };
}

