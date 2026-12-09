"use client";
// Scroll story: the wiring-sheet plan of a rooftop lifts into 3D, gets
// dusty, and is cleaned. Pinned while the reader scrolls through 4 beats.
import dynamic from "next/dynamic";
import { useEffect, useRef, useState } from "react";
import gsap from "gsap";
import { ScrollTrigger } from "gsap/ScrollTrigger";
import { useGSAP } from "@gsap/react";
import s from "./roof.module.css";

gsap.registerPlugin(ScrollTrigger, useGSAP);

const RoofScene = dynamic(() => import("./RoofScene"), { ssr: false, loading: () => <div className={s.loading} /> });

const BEATS = [
  { at: 0, k: "01 · Plan", title: "It starts as a drawing.", text: "Two rows of panels, a rail along each, and the dock at the end: the sensor head, the controller and two reference cells." },
  { at: 0.3, k: "02 · Install", title: "Then it is a roof.", text: "The dock clamps to the frame and needs no change to the panels. The rail carries a brush carriage the length of each row." },
  { at: 0.5, k: "03 · Diagnose", title: "Dust settles. The twin cell notices.", text: "One reference cell is kept clean, its twin gathers dust like the panels. When only the twin dims while the sky stays bright, the cause is dust." },
  { at: 0.78, k: "04 · Act", title: "The robot cleans at dusk, dry first.", text: "Brush out and back, check the dust sensor, mist only if dust sticks. Next morning the dock checks that output came back." },
];

function webglOk() {
  try {
    const c = document.createElement("canvas");
    return Boolean(c.getContext("webgl2") || c.getContext("webgl"));
  } catch { return false; }
}

export function RoofStory() {
  const root = useRef<HTMLElement>(null);
  const progress = useRef(0);
  const invalidateRef = useRef<(() => void) | null>(null);
  const [beat, setBeat] = useState(0);
  const [mode, setMode] = useState<"pending" | "scroll" | "static" | "none">("pending");

  useEffect(() => {
    const reduce = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    if (!webglOk()) setMode("none");
    else if (reduce) { progress.current = 0.62; setBeat(2); setMode("static"); }
    else setMode("scroll");
  }, []);

  useGSAP(() => {
    if (mode !== "scroll" || !root.current) return;
    const st = ScrollTrigger.create({
      trigger: root.current,
      start: "top top",
      end: "+=320%",
      pin: `.${s.pin}`,
      scrub: 0.7,
      onUpdate: (self) => {
        progress.current = self.progress;
        invalidateRef.current?.();
        let b = 0;
        BEATS.forEach((x, i) => { if (self.progress >= x.at) b = i; });
        setBeat((cur) => (cur === b ? cur : b));
        root.current?.style.setProperty("--p", self.progress.toFixed(4));
      },
    });
    return () => st.kill();
  }, { scope: root, dependencies: [mode] });

  return (
    <section ref={root} className={s.story} data-mode={mode} aria-labelledby="roof-story-title">
      <div className={s.pin}>
        <div className={s.canvas}>
          {mode === "scroll" || mode === "static" ? <RoofScene progress={progress} invalidateRef={invalidateRef} /> : null}
          {mode === "none" && <p className={s.noGl}>Your browser has 3D graphics switched off, so here is the story in words.</p>}
          <div className={s.grid} aria-hidden />
        </div>
        <div className={s.copy}>
          <h2 id="roof-story-title" className={s.kicker}>From the wiring sheet to the roof</h2>
          <ol className={s.beats}>
            {BEATS.map((b, i) => (
              <li key={b.k} className={s.beat} data-active={i === beat || mode === "none" ? "true" : "false"}>
                <span className={s.beatK}>{b.k}</span>
                <h3>{b.title}</h3>
                <p>{b.text}</p>
              </li>
            ))}
          </ol>
          {mode === "scroll" && <div className={s.meter} aria-hidden><span /></div>}
        </div>
      </div>
    </section>
  );
}
