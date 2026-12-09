"use client";
// Home: "sense, diagnose, decide, act" as four small line drawings that draw
// themselves in when they scroll into view, then loop the step highlight.
import { useRef, useState, useEffect } from "react";
import gsap from "gsap";
import { ScrollTrigger } from "gsap/ScrollTrigger";
import { useGSAP } from "@gsap/react";
import s from "./site.module.css";
import l from "./loop.module.css";

gsap.registerPlugin(ScrollTrigger, useGSAP);

const STEPS = [
  { t: "Sense", p: "Panel volts and amps, a clean and a dusty reference cell, an optical dust sensor, temperatures and sky data.",
    g: <><circle cx="24" cy="22" r="9" /><path d="M24 4v5M24 35v5M6 22h5M37 22h5M11 9l3.5 3.5M33.5 31.5L37 35M37 9l-3.5 3.5M14.5 31.5L11 35" /><path d="M44 46h28l-6 14H38z" /><path d="M30 36l12 8" /></> },
  { t: "Diagnose", p: "Measured power against expected. Every 15 minutes a capacitor I–V sweep shows the curve's shape.",
    g: <><path d="M6 8v52h66" /><path d="M8 18h34c8 0 14 6 18 16l6 24" /><path d="M8 26h22c4 0 6 3 8 8l4 2h8c4 0 7 6 10 22" strokeDasharray="3 4" /></> },
  { t: "Decide", p: "Dust, cloud, shade, wiring or a dirty sensor. When sources disagree the verdict is “uncertain”, never a guess.",
    g: <><circle cx="12" cy="34" r="5" /><path d="M17 34h14M31 34l14-20M31 34h16M31 34l14 20" /><circle cx="52" cy="12" r="5" /><circle cx="54" cy="34" r="5" /><circle cx="52" cy="56" r="5" /><path d="M62 12h10M64 34h8M62 56h10" /></> },
  { t: "Act", p: "Dust: the robot cleans at dusk, dry first. Shade or wiring: the right person is told. Cloud: nothing.",
    g: <><path d="M4 50h72M4 58h72" /><rect x="18" y="30" width="14" height="24" /><path d="M36 42h30" strokeDasharray="2 5" /><path d="M8 26c4-4 8-4 12 0" /></> },
];

export function LoopSteps() {
  const root = useRef<HTMLOListElement>(null);
  const [on, setOn] = useState(-1);

  useGSAP(() => {
    const reduce = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    const paths = gsap.utils.toArray<SVGGeometryElement>(`.${l.glyph} *`);
    if (reduce) { setOn(0); return; }
    paths.forEach((p) => {
      const len = p.getTotalLength ? p.getTotalLength() : 100;
      gsap.set(p, { strokeDasharray: p.getAttribute("stroke-dasharray") ? undefined : len, strokeDashoffset: p.getAttribute("stroke-dasharray") ? 0 : len });
    });
    const tl = gsap.timeline({ scrollTrigger: { trigger: root.current, start: "top 78%", once: true }, onComplete: () => setOn(0) });
    gsap.utils.toArray<HTMLElement>(`.${l.item}`).forEach((li, k) => {
      tl.to(li.querySelectorAll(`.${l.glyph} *`), { strokeDashoffset: 0, duration: 0.7, stagger: 0.05, ease: "power2.out" }, k * 0.22);
      tl.fromTo(li.querySelectorAll("h3, p"), { y: 12, opacity: 0 }, { y: 0, opacity: 1, duration: 0.5, stagger: 0.06 }, k * 0.22 + 0.15);
    });
  }, { scope: root });

  // After the draw-in, a slow highlight walks the loop: it never stops asking.
  useEffect(() => {
    if (on < 0) return;
    const id = setInterval(() => setOn((x) => (x + 1) % STEPS.length), 2200);
    return () => clearInterval(id);
  }, [on < 0]); // eslint-disable-line react-hooks/exhaustive-deps

  return (
    <ol ref={root} className={`${s.steps} ${l.loop}`}>
      {STEPS.map((x, k) => (
        <li key={x.t} className={`${s.step} ${l.item}`} data-on={k === on}>
          <svg viewBox="0 0 80 64" className={l.glyph} aria-hidden fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">{x.g}</svg>
          <h3>{x.t}</h3>
          <p>{x.p}</p>
        </li>
      ))}
    </ol>
  );
}
