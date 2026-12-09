"use client";
// Home: "sense, diagnose, decide, act" as four small line drawings that draw
// themselves in (CSS, pathLength=1) when they scroll into view, then a slow
// highlight walks the loop. With reduced motion everything is drawn and still.
import { useEffect, useRef, useState } from "react";
import s from "./site.module.css";
import l from "./loop.module.css";

const STEPS = [
  { t: "Sense", p: "Panel volts and amps, a clean and a dusty reference cell, an optical dust sensor, temperatures and sky data.",
    g: <><circle pathLength="1" cx="24" cy="22" r="9" /><path pathLength="1" d="M24 4v5M24 35v5M6 22h5M37 22h5M11 9l3.5 3.5M33.5 31.5L37 35M37 9l-3.5 3.5M14.5 31.5L11 35" /><path pathLength="1" d="M44 46h28l-6 14H38z" /><path pathLength="1" d="M30 36l12 8" /></> },
  { t: "Diagnose", p: "Measured power against expected. Every 15 minutes a capacitor I–V sweep shows the curve's shape.",
    g: <><path pathLength="1" d="M6 8v52h66" /><path pathLength="1" d="M8 18h34c8 0 14 6 18 16l6 24" /><path d="M8 26h22c4 0 6 3 8 8l4 2h8c4 0 7 6 10 22" strokeDasharray="3 4" /></> },
  { t: "Decide", p: "Dust, cloud, shade, wiring or a dirty sensor. When sources disagree the verdict is “uncertain”, never a guess.",
    g: <><circle pathLength="1" cx="12" cy="34" r="5" /><path pathLength="1" d="M17 34h14M31 34l14-20M31 34h16M31 34l14 20" /><circle pathLength="1" cx="52" cy="12" r="5" /><circle pathLength="1" cx="54" cy="34" r="5" /><circle pathLength="1" cx="52" cy="56" r="5" /><path pathLength="1" d="M62 12h10M64 34h8M62 56h10" /></> },
  { t: "Act", p: "Dust: the robot cleans at dusk, dry first. Shade or wiring: the right person is told. Cloud: nothing.",
    g: <><path pathLength="1" d="M4 50h72M4 58h72" /><rect pathLength="1" x="18" y="30" width="14" height="24" /><path d="M36 42h30" strokeDasharray="2 5" /><path pathLength="1" d="M8 26c4-4 8-4 12 0" /></> },
];

export function LoopSteps() {
  const root = useRef<HTMLOListElement>(null);
  const [drawn, setDrawn] = useState(false);
  const [on, setOn] = useState(-1);

  useEffect(() => {
    const el = root.current;
    if (!el) return;
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) { setDrawn(true); return; }
    const io = new IntersectionObserver(([e]) => {
      if (e.isIntersecting) { setDrawn(true); io.disconnect(); }
    }, { rootMargin: "0px 0px -20% 0px" });
    io.observe(el);
    return () => io.disconnect();
  }, []);

  // After the draw-in, a slow highlight walks the loop: it never stops asking.
  useEffect(() => {
    if (!drawn || window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    let id = 0;
    const start = window.setTimeout(() => {
      setOn(0);
      id = window.setInterval(() => setOn((x) => (x + 1) % STEPS.length), 2200);
    }, 1400);
    return () => { window.clearTimeout(start); window.clearInterval(id); };
  }, [drawn]);

  return (
    <ol ref={root} className={`${s.steps} ${l.loop}`} data-drawn={drawn}>
      {STEPS.map((x, k) => (
        <li key={x.t} className={`${s.step} ${l.item}`} data-on={k === on} data-k={k}>
          <svg viewBox="0 0 80 64" className={l.glyph} aria-hidden fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">{x.g}</svg>
          <h3>{x.t}</h3>
          <p>{x.p}</p>
        </li>
      ))}
    </ol>
  );
}
