"use client";
// How-it-works: step through six situations and watch the four reference
// layers react. A 2D drawing of the roof, animated on every step.
import { useEffect, useRef, useState } from "react";
import gsap from "gsap";
import { useGSAP } from "@gsap/react";
import s from "./stepper.module.css";

gsap.registerPlugin(useGSAP);

type Stance = "ok" | "low" | "high" | "off";
interface Scenario {
  key: string; name: string; verdict: string; tone: "cloud" | "dust" | "ref" | "wiring" | "shade" | "quiet";
  sun: number;            // 0..1 brightness reaching the roof
  cloud: boolean; panelDust: boolean; twinDust: boolean; cleanDirty: boolean; couponDust: boolean;
  sky: Stance; shade: boolean; wiring: boolean;
  layers: [Stance, Stance, Stance, Stance, Stance];   // clean, twin, dust, sky, panel
  why: string;
}

const S: Scenario[] = [
  { key: "cloud", name: "Passing cloud", verdict: "Cloud: no action", tone: "cloud", sun: 0.35, cloud: true, panelDust: false, twinDust: false, cleanDirty: false, couponDust: false, sky: "low", shade: false, wiring: false,
    layers: ["low", "low", "ok", "low", "low"], why: "Both cells and the sky data drop together. The light fell, not the panel." },
  { key: "dust", name: "Panels dusty", verdict: "Dust: clean at dusk", tone: "dust", sun: 1, cloud: false, panelDust: true, twinDust: true, cleanDirty: false, couponDust: true, sky: "ok", shade: false, wiring: false,
    layers: ["ok", "low", "high", "ok", "low"], why: "The clean cell and the sky say the light is normal. The twin and the dust sensor both see dust." },
  { key: "ref", name: "Clean cell dirty", verdict: "Sensor fault: wipe the cell", tone: "ref", sun: 1, cloud: false, panelDust: false, twinDust: false, cleanDirty: true, couponDust: false, sky: "ok", shade: false, wiring: false,
    layers: ["low", "high", "ok", "ok", "high"], why: "The panel beats its own reference (PR above 1.05). The reference is wrong, so sky data stands in." },
  { key: "wiring", name: "Wiring fault", verdict: "Electrical: call the installer", tone: "wiring", sun: 1, cloud: false, panelDust: false, twinDust: false, cleanDirty: false, couponDust: false, sky: "ok", shade: false, wiring: true,
    layers: ["ok", "ok", "ok", "ok", "low"], why: "Every light source is normal and output fell in one step. Flagged in under two minutes." },
  { key: "shade", name: "New shading", verdict: "Shade: check for an obstruction", tone: "shade", sun: 1, cloud: false, panelDust: false, twinDust: false, cleanDirty: false, couponDust: false, sky: "ok", shade: true, wiring: false,
    layers: ["ok", "ok", "ok", "ok", "low"], why: "Same hour every day, and the I–V curve grows a step: part of the panel is in shadow." },
  { key: "sky", name: "Sky data wrong", verdict: "Forecast miss: ignore sky data", tone: "quiet", sun: 1, cloud: false, panelDust: false, twinDust: false, cleanDirty: false, couponDust: false, sky: "off", shade: false, wiring: false,
    layers: ["ok", "ok", "ok", "off", "ok"], why: "Only the forecast disagrees. Sky data confirms trends; it never overrules two cells on the roof." },
];

const LAYER_NAMES = ["Clean cell", "Twin cell", "Dust sensor", "Sky data", "Panel"];
const STANCE_WORD: Record<Stance, string> = { ok: "Normal", low: "Low", high: "High", off: "Off" };

export function LayerStepper() {
  const [i, setI] = useState(1);
  const [auto, setAuto] = useState(true);
  const root = useRef<HTMLDivElement>(null);
  const sc = S[i];

  // Auto-advance while on screen, until the reader takes over.
  useEffect(() => {
    if (!auto || window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    let visible = false;
    const io = new IntersectionObserver(([e]) => { visible = e.isIntersecting; }, { threshold: 0.4 });
    if (root.current) io.observe(root.current);
    const id = setInterval(() => { if (visible) setI((x) => (x + 1) % S.length); }, 5200);
    return () => { clearInterval(id); io.disconnect(); };
  }, [auto]);

  useGSAP(() => {
    const reduce = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    if (reduce) return;
    const tl = gsap.timeline();
    tl.fromTo(`.${s.chip}`, { y: 8, opacity: 0 }, { y: 0, opacity: 1, duration: 0.35, stagger: 0.07, ease: "power2.out" }, 0);
    tl.fromTo(`.${s.verdict}`, { y: 10, opacity: 0 }, { y: 0, opacity: 1, duration: 0.4, ease: "power2.out" }, 0.25);
    if (sc.cloud) tl.fromTo(`.${s.cloud}`, { x: -140 }, { x: 0, duration: 1.1, ease: "power2.out" }, 0);
    if (sc.panelDust || sc.twinDust || sc.couponDust) tl.fromTo(`.${s.mote}`, { y: -60, opacity: 0 }, { y: 0, opacity: 1, duration: 0.8, stagger: { each: 0.01, from: "random" }, ease: "power1.in" }, 0);
    if (sc.wiring) tl.fromTo(`.${s.spark}`, { scale: 0.2, opacity: 0, transformOrigin: "50% 50%" }, { scale: 1, opacity: 1, duration: 0.25, repeat: 3, yoyo: true }, 0.2);
    if (sc.shade) tl.fromTo(`.${s.shadow}`, { skewX: -30, opacity: 0 }, { skewX: 0, opacity: 0.85, duration: 0.9, ease: "power2.out" }, 0);
  }, { scope: root, dependencies: [i] });

  const go = (n: number) => { setAuto(false); setI((n + S.length) % S.length); };
  const motes = (x: number, y: number, w: number, h: number, n: number, key: string) =>
    Array.from({ length: n }, (_, k) => <circle key={`${key}${k}`} className={s.mote} cx={x + ((k * 37) % w)} cy={y + ((k * 53) % h)} r={1.6 + (k % 3) * 0.6} />);

  return (
    <div ref={root} className={s.stepper} data-tone={sc.tone}>
      <div className={s.nav} role="tablist" aria-label="Situations" onKeyDown={(e) => {
        if (e.key === "ArrowDown" || e.key === "ArrowRight") { e.preventDefault(); go(i + 1); }
        if (e.key === "ArrowUp" || e.key === "ArrowLeft") { e.preventDefault(); go(i - 1); }
      }}>
        {S.map((x, k) => (
          <button key={x.key} role="tab" aria-selected={k === i} tabIndex={k === i ? 0 : -1} className={s.tab} data-tone={x.tone} onClick={() => go(k)}>
            <span className={s.tabNum}>{String(k + 1).padStart(2, "0")}</span>{x.name}
          </button>
        ))}
        <div className={s.navFoot}>
          <button className={s.arrow} onClick={() => go(i - 1)} aria-label="Previous situation">←</button>
          <button className={s.arrow} onClick={() => go(i + 1)} aria-label="Next situation">→</button>
          <span>{auto ? "Playing. Pick one to stop." : "Use ← → to step."}</span>
        </div>
      </div>

      <div className={s.stage} role="tabpanel" aria-live="polite">
        <svg viewBox="0 0 640 360" className={s.svg} role="img" aria-label={`${sc.name}: ${sc.why}`}>
          {/* Sun and light */}
          <g style={{ opacity: 0.25 + 0.75 * sc.sun }} className={s.fade}>
            <circle cx="90" cy="62" r="30" className={s.sun} />
            {Array.from({ length: 8 }, (_, k) => {
              const a = (k / 8) * Math.PI * 2;
              return <line key={k} x1={90 + Math.cos(a) * 40} y1={62 + Math.sin(a) * 40} x2={90 + Math.cos(a) * 52} y2={62 + Math.sin(a) * 52} className={s.ray} />;
            })}
            {[0, 1, 2, 3].map((k) => <line key={`b${k}`} x1={120 + k * 40} y1={90} x2={250 + k * 90} y2={210} className={s.beam} />)}
          </g>
          {sc.cloud && (
            <g className={s.cloud}>
              <ellipse cx="150" cy="70" rx="70" ry="26" /><ellipse cx="110" cy="80" rx="44" ry="22" /><ellipse cx="200" cy="82" rx="46" ry="20" />
            </g>
          )}
          {/* Sky data */}
          <g transform="translate(560 54)" className={s.fade} style={{ opacity: sc.sky === "off" ? 0.35 : 1 }}>
            {[0, 1, 2].map((k) => <path key={k} d={`M ${-10 - k * 9} ${6 - k * 4} a ${12 + k * 9} ${12 + k * 9} 0 0 1 ${20 + k * 18} 0`} className={s.wifi} />)}
            <circle cx="0" cy="10" r="3" className={s.wifiDot} />
            {sc.sky === "off" && <line x1="-28" y1="-22" x2="28" y2="18" className={s.cross} />}
          </g>
          {/* Panel row */}
          <g transform="translate(240 200) skewX(-22)">
            {[0, 1, 2, 3].map((k) => (
              <g key={k}>
                <rect x={k * 74} y="0" width="70" height="56" className={s.panel} />
                {[1, 2, 3].map((m) => <line key={m} x1={k * 74 + m * 17.5} y1="0" x2={k * 74 + m * 17.5} y2="56" className={s.busbar} />)}
              </g>
            ))}
            {sc.panelDust && motes(4, 4, 288, 48, 60, "p")}
            {sc.shade && <path className={s.shadow} d="M 222 0 L 292 0 L 292 56 L 190 56 Z" />}
            {sc.wiring && <g className={s.spark}><path d="M 300 20 l 12 -8 l -4 10 l 12 -4 l -14 14 l 4 -9 z" /></g>}
          </g>
          {/* Reference cells and dust coupon on the dock */}
          <g transform="translate(40 250)">
            <rect x="0" y="0" width="150" height="74" rx="3" className={s.dock} />
            <rect x="12" y="12" width="36" height="36" className={`${s.cell} ${sc.cleanDirty ? s.dim : ""}`} />
            <rect x="58" y="12" width="36" height="36" className={`${s.cell} ${sc.twinDust ? s.dim : ""}`} />
            {sc.twinDust && motes(60, 14, 32, 32, 14, "t")}
            {sc.cleanDirty && motes(14, 14, 32, 32, 18, "c")}
            <rect x="104" y="16" width="34" height="28" className={s.coupon} />
            {sc.couponDust && motes(106, 18, 30, 24, 10, "d")}
            <line x1="121" y1="58" x2="121" y2="44" className={s.ir} />
            <text x="30" y="64" className={s.cap}>clean</text><text x="76" y="64" className={s.cap}>twin</text><text x="121" y="64" className={s.cap}>dust</text>
          </g>
        </svg>

        <ul className={s.chips}>
          {LAYER_NAMES.map((n, k) => (
            <li key={n} className={s.chip} data-stance={sc.layers[k]}>
              <span>{n}</span><b>{STANCE_WORD[sc.layers[k]]}</b>
            </li>
          ))}
        </ul>
        <div className={s.verdict}>
          <b>{sc.verdict}</b>
          <p>{sc.why}</p>
        </div>
      </div>
    </div>
  );
}
