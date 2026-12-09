"use client";
// How it works: six situations, four witnesses. The scene is a 2D drawing of
// the real Nexify rig, traced from the team's Fusion 360 model (the same one
// the 3D hero uses) in three layers: the rig, the brush carriage and the dock
// cover, so the carriage can run along the rails and park inside the dock.
// public/media/rig/*.svg; how they were made is in scripts/rig/README.md.
//
// One scene stays mounted and eases from state to state (CSS transitions on
// opacity and transform only, so it stays smooth on cheap phones). The one
// sequenced move, the cleaning pass, uses the Web Animations API.
import { useCallback, useEffect, useRef, useState } from "react";
import s from "./stepper.module.css";

type Stance = "ok" | "low" | "high" | "off";
type Tone = "cloud" | "dust" | "ref" | "wiring" | "shade" | "quiet";
interface Scenario {
  key: string; name: string; verdict: string; tone: Tone; why: string;
  // What the scene shows
  cloud?: boolean; dust?: boolean; twinDust?: boolean; cleanDirty?: boolean; shade?: boolean; wiring?: boolean; skyOff?: boolean;
  clean?: boolean;                                         // the robot runs a cleaning pass
  layers: [Stance, Stance, Stance, Stance, Stance];        // clean, twin, dust, sky, panel
  hold: number;                                            // ms on screen while auto-playing
}

const S: Scenario[] = [
  { key: "cloud", name: "Passing cloud", verdict: "Cloud: no action", tone: "cloud", cloud: true, hold: 5600,
    layers: ["low", "low", "ok", "low", "low"], why: "Both cells and the sky data drop together. The light fell, not the panel." },
  { key: "dust", name: "Panels dusty", verdict: "Dust: clean at dusk", tone: "dust", dust: true, twinDust: true, clean: true, hold: 9000,
    layers: ["ok", "low", "high", "ok", "low"], why: "The clean cell and the sky say the light is normal. The twin and the dust sensor both see dust." },
  { key: "ref", name: "Clean cell dirty", verdict: "Sensor fault: wipe the cell", tone: "ref", cleanDirty: true, hold: 5600,
    layers: ["low", "high", "ok", "ok", "high"], why: "The panel beats its own reference (PR above 1.05). The reference is wrong, so sky data stands in." },
  { key: "wiring", name: "Wiring fault", verdict: "Electrical: call the installer", tone: "wiring", wiring: true, hold: 5600,
    layers: ["ok", "ok", "ok", "ok", "low"], why: "Every light source is normal and output fell in one step. Flagged in under two minutes." },
  { key: "shade", name: "New shading", verdict: "Shade: check for an obstruction", tone: "shade", shade: true, hold: 5600,
    layers: ["ok", "ok", "ok", "ok", "low"], why: "Same hour every day, and the I–V curve grows a step: part of the panel is in shadow." },
  { key: "sky", name: "Sky data wrong", verdict: "Forecast miss: ignore sky data", tone: "quiet", skyOff: true, hold: 5600,
    layers: ["ok", "ok", "ok", "off", "ok"], why: "Only the forecast disagrees. Sky data confirms trends; it never overrules two cells on the roof." },
];

const LAYER_NAMES = ["Clean cell", "Twin cell", "Dust sensor", "Sky data", "Panel output"];
const STANCE_WORD: Record<Stance, string> = { ok: "Normal", low: "Low", high: "High", off: "Ignored" };

// Geometry of the drawing (viewBox 0 0 1200 902), from the same camera as the trace.
// One metre of carriage travel along the rails moves it by RAIL on screen.
const RAIL = { x: 493.7, y: 132.9 };
const at = (m: number) => `translate(${(RAIL.x * m).toFixed(1)}px, ${(RAIL.y * m).toFixed(1)}px)`;
// The resting position as an SVG attribute: the page's CSP blocks inline style attributes.
const PARK_ATTR = `translate(${(RAIL.x * 0.91).toFixed(1)} ${(RAIL.y * 0.91).toFixed(1)})`;
const PARK = at(0.91);   // inside the dock
const FAR = at(-0.5);    // far end of the rails
const GLASS = "141,412 615,539 803,306 330,180";
const TWIN = "656,550 697,498 767,517 726,569";
// Everything left of the brush line; moves with the carriage so the glass behind it is clean.
const UNSWEPT = "826.6,-74.1 122.2,797.5 -1477.8,366.5 -773.4,-505.1";

// Dust: fixed pseudo-random grains, so server and browser draw the same thing.
const GRAINS = Array.from({ length: 150 }, (_, k) => {
  const r = (n: number) => ((Math.sin(k * 12.9898 + n * 78.233) * 43758.5453) % 1 + 1) % 1;
  return { x: 120 + r(1) * 700, y: 170 + r(2) * 380, r: 1.4 + r(3) * 2.6, o: 0.45 + r(4) * 0.5 };
});

type Run = "idle" | "running" | "done";

export function LayerStepper() {
  const [i, setI] = useState(1);
  const [auto, setAuto] = useState(true);
  const [run, setRun] = useState<Run>("idle");
  const root = useRef<HTMLDivElement>(null);
  const carriage = useRef<SVGGElement>(null);
  const sweep = useRef<SVGPolygonElement>(null);
  const dusk = useRef<HTMLDivElement>(null);
  const tabs = useRef<HTMLDivElement>(null);
  const visible = useRef(false);
  const sc = S[i];

  // Is the stage on screen? Auto-play and the cleaning pass only run while it is.
  useEffect(() => {
    const io = new IntersectionObserver(([e]) => { visible.current = e.isIntersecting; }, { threshold: 0.35 });
    if (root.current) io.observe(root.current);
    return () => io.disconnect();
  }, []);

  // Auto-advance, one situation at a time, until the reader takes over.
  useEffect(() => {
    if (!auto || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    let id = 0;
    const tick = () => {
      id = window.setTimeout(() => { if (visible.current && !document.hidden) setI((x) => (x + 1) % S.length); else tick(); }, S[i].hold);
    };
    tick();
    return () => window.clearTimeout(id);
  }, [auto, i]);

  // The cleaning pass: dusk falls, the carriage leaves the dock, brushes to the far
  // end and comes back. The glass behind the brush is clean.
  useEffect(() => {
    setRun("idle");
    const c = carriage.current, w = sweep.current, d = dusk.current;
    if (!sc.clean || !c || !w || !d) return;
    if (matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    const anims: Animation[] = [];
    const t0 = window.setTimeout(() => {
      setRun("running");
      const ease = "cubic-bezier(0.45, 0, 0.25, 1)";
      anims.push(d.animate([{ opacity: 0 }, { opacity: 1, offset: 0.12 }, { opacity: 1, offset: 0.85 }, { opacity: 0 }], { duration: 5600, fill: "both" }));
      anims.push(c.animate([{ transform: PARK }, { transform: PARK, offset: 0.1 }, { transform: FAR, offset: 0.55 }, { transform: FAR, offset: 0.6 }, { transform: PARK }], { duration: 5600, easing: ease, fill: "both" }));
      anims.push(w.animate([{ transform: PARK }, { transform: PARK, offset: 0.1 }, { transform: FAR, offset: 0.55 }, { transform: FAR }], { duration: 5600, easing: ease, fill: "both" }));
      anims[1].finished.then(() => setRun("done")).catch(() => {});
    }, 1500);
    return () => { window.clearTimeout(t0); anims.forEach((a) => a.cancel()); };
  }, [sc.clean, i]);

  // Keep the chosen situation in view in the sideways strip on phones.
  useEffect(() => {
    const strip = tabs.current, el = strip?.children[i] as HTMLElement | undefined;
    if (!strip || !el || strip.scrollWidth <= strip.clientWidth) return;
    strip.scrollTo({ left: el.offsetLeft - (strip.clientWidth - el.offsetWidth) / 2, behavior: "smooth" });
  }, [i]);

  const go = useCallback((n: number) => { setAuto(false); setI((n + S.length) % S.length); }, []);

  const status = sc.clean
    ? run === "running" ? "Dusk: dry brush pass" : run === "done" ? "Cleaned. Output checked tomorrow" : "Reading the four layers"
    : "Reading the four layers";

  return (
    <div ref={root} className={s.stepper} data-tone={sc.tone}>
      <div className={s.nav}>
        <div ref={tabs} className={s.tabList} role="tablist" aria-label="Situations" onKeyDown={(e) => {
          if (e.key === "ArrowDown" || e.key === "ArrowRight") { e.preventDefault(); go(i + 1); }
          if (e.key === "ArrowUp" || e.key === "ArrowLeft") { e.preventDefault(); go(i - 1); }
        }}>
          {S.map((x, k) => (
            <button key={x.key} role="tab" id={`sit-${x.key}`} aria-selected={k === i} aria-controls="sit-panel" tabIndex={k === i ? 0 : -1}
              className={s.tab} data-tone={x.tone} onClick={() => go(k)}>
              <span className={s.tabNum}>{String(k + 1).padStart(2, "0")}</span>{x.name}
            </button>
          ))}
        </div>
        <div className={s.navFoot}>
          <button className={s.arrow} onClick={() => go(i - 1)} aria-label="Previous situation">←</button>
          <button className={s.arrow} onClick={() => go(i + 1)} aria-label="Next situation">→</button>
          <span className={s.count}>{i + 1} of {S.length}</span>
          <span className={s.hint}>{auto ? "Playing. Pick one to stop." : "Use ← → to step."}</span>
        </div>
      </div>

      <div className={s.stage} id="sit-panel" role="tabpanel" aria-labelledby={`sit-${sc.key}`}>
        <div className={s.scene}>
          <div ref={dusk} className={s.dusk} aria-hidden />
          <svg viewBox="60 20 1120 790" className={s.svg} role="img" aria-label={`The Nexify rig. ${sc.name}: ${sc.why}`}
            data-cloud={!!sc.cloud} data-dust={!!sc.dust} data-twin={!!sc.twinDust} data-shade={!!sc.shade} data-wiring={!!sc.wiring} data-sky={sc.skyOff ? "off" : "on"}>
            <defs>
              <linearGradient id="st-sheen" x1="0" y1="0" x2="1" y2="1">
                <stop offset="0" stopColor="#ffe2a0" stopOpacity="0.32" /><stop offset="0.5" stopColor="#ffe2a0" stopOpacity="0.06" /><stop offset="1" stopColor="#ffe2a0" stopOpacity="0" />
              </linearGradient>
              <linearGradient id="st-shadow" x1="0" y1="0" x2="1" y2="0">
                <stop offset="0" stopColor="#0d0c0b" stopOpacity="0.8" /><stop offset="0.85" stopColor="#0d0c0b" stopOpacity="0.7" /><stop offset="1" stopColor="#0d0c0b" stopOpacity="0" />
              </linearGradient>
              <radialGradient id="st-spark"><stop offset="0" stopColor="#eb6263" stopOpacity="0.6" /><stop offset="1" stopColor="#eb6263" stopOpacity="0" /></radialGradient>
              <radialGradient id="st-glow"><stop offset="0" stopColor="#f5b83a" stopOpacity="0.55" /><stop offset="1" stopColor="#f5b83a" stopOpacity="0" /></radialGradient>
              <clipPath id="st-glass"><polygon points={GLASS} /></clipPath>
              <clipPath id="st-twin"><polygon points={TWIN} /></clipPath>
              {/* Everything the brush has not reached yet. It moves with the carriage. */}
              <clipPath id="st-unswept"><polygon ref={sweep} points={UNSWEPT} transform={PARK_ATTR} /></clipPath>
            </defs>

            {/* Sky: sun, cloud, dusk */}
            <g className={s.sun}>
              <circle cx="168" cy="96" r="70" fill="url(#st-glow)" />
              <circle cx="168" cy="96" r="30" fill="#f5b83a" />
              {Array.from({ length: 8 }, (_, k) => {
                const a = (k / 8) * Math.PI * 2;
                return <line key={k} x1={168 + Math.cos(a) * 41} y1={96 + Math.sin(a) * 41} x2={168 + Math.cos(a) * 52} y2={96 + Math.sin(a) * 52} stroke="#f5b83a" strokeWidth="4" strokeLinecap="round" />;
              })}
            </g>
            <g className={s.cloud}>
              <path d="M118 112 a34 34 0 0 1 30 -50 a46 46 0 0 1 86 -6 a32 32 0 0 1 44 34 a24 24 0 0 1 -6 22 z" fill="#c9c2b4" />
              <path d="M160 132 a26 26 0 0 1 24 -38 a36 36 0 0 1 66 -2 a24 24 0 0 1 30 40 z" fill="#aaa294" opacity="0.9" />
            </g>

            {/* Sky data: forecast over Wi-Fi */}
            <g className={s.skyData} transform="translate(1088 92)">
              <path d="M-34 14 a18 18 0 0 1 8 -32 a26 26 0 0 1 48 0 a16 16 0 0 1 4 32 z" fill="none" stroke="#c9c2b4" strokeWidth="4" strokeLinejoin="round" />
              {[0, 1, 2].map((k) => <path key={k} d={`M ${-7 - k * 8} ${40 - k * 5} a ${9 + k * 8} ${9 + k * 8} 0 0 1 ${14 + k * 16} 0`} fill="none" stroke="#c9c2b4" strokeWidth="3.5" strokeLinecap="round" />)}
              <circle cx="0" cy="44" r="3.5" fill="#c9c2b4" />
              <line className={s.skyCross} x1="-44" y1="-26" x2="40" y2="52" stroke="#eb6263" strokeWidth="5" strokeLinecap="round" />
              <text x="0" y="78" className={s.svgLabel} textAnchor="middle">Sky data</text>
            </g>

            {/* The rig */}
            <image href="/media/rig/rig-base.svg" x="0" y="0" width="1200" height="902" />
            <g clipPath="url(#st-glass)">
              <polygon points={GLASS} fill="url(#st-sheen)" className={s.sheen} />
              <polygon points={GLASS} fill="#0b0f1e" className={s.dim} />
              <g clipPath="url(#st-unswept)">
                <g className={s.dust}>
                  <polygon points={GLASS} fill="#b98a3e" opacity="0.32" />
                  {GRAINS.map((g, k) => <circle key={k} cx={g.x} cy={g.y} r={g.r} fill="#d6a24a" opacity={g.o} />)}
                </g>
              </g>
              <g className={s.shadow}><polygon points="60,180 420,170 360,560 60,560" fill="url(#st-shadow)" /></g>
            </g>
            <g clipPath="url(#st-twin)" className={s.twinDust}>
              <polygon points={TWIN} fill="#b98a3e" opacity="0.5" />
              {GRAINS.slice(0, 30).map((g, k) => <circle key={k} cx={660 + (g.x % 100)} cy={500 + (g.y % 70)} r={g.r * 0.8} fill="#d6a24a" />)}
            </g>
            <g ref={carriage} transform={PARK_ATTR}>
              <image href="/media/rig/rig-carriage.svg" x="0" y="0" width="1200" height="902" />
            </g>
            <image href="/media/rig/rig-cover.svg" x="0" y="0" width="1200" height="902" />

            {/* Wiring fault: the panel's connector, where its cable leaves the frame */}
            <g className={s.wire}>
              <path d="M226 452 C 214 500, 190 540, 176 600" fill="none" stroke="#7a7266" strokeWidth="5" strokeLinecap="round" />
              <circle cx="219" cy="486" r="40" fill="url(#st-spark)" className={s.sparkGlow} />
              <rect x="205" y="476" width="28" height="18" rx="3" fill="#36322d" stroke="#eb6263" strokeWidth="3" transform="rotate(-70 219 485)" />
              <path className={s.spark} d="M236 462 l22 -28 l-6 20 l22 -8 l-28 34 l6 -17 z" fill="#ffd166" stroke="#eb6263" strokeWidth="1.5" strokeLinejoin="round" />
            </g>
          </svg>

          <p className={s.status} data-run={run}><i aria-hidden />{status}</p>

          {/* The sensor head, close up: what the four layers look at. */}
          <div className={s.head} aria-hidden>
            <p>Sensor head</p>
            <div className={s.cells}>
              <figure data-on={!!sc.cleanDirty}><svg viewBox="0 0 40 40"><rect x="2" y="2" width="36" height="36" className={s.cell} /><g className={s.grime}>{GRAINS.slice(40, 62).map((g, k) => <circle key={k} cx={4 + (g.x % 32)} cy={4 + (g.y % 32)} r={g.r * 0.9} />)}</g></svg><figcaption>Clean</figcaption></figure>
              <figure data-on={!!sc.twinDust}><svg viewBox="0 0 40 40"><rect x="2" y="2" width="36" height="36" className={s.cell} /><g className={s.grime}>{GRAINS.slice(70, 92).map((g, k) => <circle key={k} cx={4 + (g.x % 32)} cy={4 + (g.y % 32)} r={g.r * 0.7} />)}</g></svg><figcaption>Twin</figcaption></figure>
              <figure data-on={!!sc.dust}><svg viewBox="0 0 40 40"><rect x="2" y="8" width="36" height="24" rx="2" className={s.coupon} /><g className={s.grime}>{GRAINS.slice(100, 112).map((g, k) => <circle key={k} cx={5 + (g.x % 30)} cy={10 + (g.y % 20)} r={g.r * 0.6} />)}</g><line x1="20" y1="38" x2="20" y2="20" className={s.ir} /><circle cx="20" cy="38" r="2.5" fill="#eb6263" /></svg><figcaption>Dust</figcaption></figure>
            </div>
          </div>
        </div>

        <ul className={s.readings}>
          {LAYER_NAMES.map((n, k) => (
            <li key={n} className={s.reading} data-stance={sc.layers[k]}>
              <span className={s.rName}>{n}</span>
              <b className={s.rWord}>{STANCE_WORD[sc.layers[k]]}</b>
              <span className={s.track} aria-hidden><i /></span>
            </li>
          ))}
        </ul>
        <div className={s.verdict} aria-live="polite" key={sc.key}>
          <b>{sc.verdict}</b>
          <p>{sc.why}</p>
        </div>
      </div>
    </div>
  );
}
