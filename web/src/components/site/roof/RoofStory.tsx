"use client";
// Scroll story: the wiring-sheet plan of a rooftop lifts into 3D, gets
// dusty, and is cleaned. Pinned while the reader scrolls through 4 beats.
// On devices that can't afford WebGL (see canRun3D) or with reduced motion,
// the story is a still frame plus all four beats as text. GSAP and the scene
// load only when the live version runs.
import dynamic from "next/dynamic";
import { useEffect, useRef, useState } from "react";
import { canRun3D } from "../three/capable";
import s from "./roof.module.css";

const RoofScene = dynamic(() => import("./RoofScene"), { ssr: false });

const BEATS = [
  { at: 0, k: "01 · Plan", title: "It starts as a drawing.", text: "Two rows of panels, a rail along each, and the dock at the end: the sensor head, the controller and two reference cells." },
  { at: 0.3, k: "02 · Install", title: "Then it is a roof.", text: "The dock clamps to the frame and needs no change to the panels. The rail carries a brush carriage the length of each row." },
  { at: 0.5, k: "03 · Diagnose", title: "Dust settles. The twin cell notices.", text: "One reference cell is kept clean, its twin gathers dust like the panels. When only the twin dims while the sky stays bright, the cause is dust." },
  { at: 0.78, k: "04 · Act", title: "The robot cleans at dusk, dry first.", text: "Brush out and back, check the dust sensor, mist only if dust sticks. Next morning the dock checks that output came back." },
];

export function RoofStory() {
  const root = useRef<HTMLElement>(null);
  const progress = useRef(0);
  const invalidateRef = useRef<(() => void) | null>(null);
  const [beat, setBeat] = useState(0);
  const [mode, setMode] = useState<"pending" | "scroll" | "none">("pending");
  const pinRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (canRun3D()) setMode("scroll");
    else setMode("none");
  }, []);

  useEffect(() => {
    if (mode !== "scroll" || !root.current) return;
    let kill = () => {};
    let cancelled = false;
    (async () => {
      const [{ default: gsap }, { ScrollTrigger }] = await Promise.all([import("gsap"), import("gsap/ScrollTrigger")]);
      if (cancelled || !root.current) return;
      gsap.registerPlugin(ScrollTrigger);
      const st = ScrollTrigger.create({
        trigger: root.current,
        start: "top top",
        end: "+=320%",
        pin: pinRef.current,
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
      kill = () => st.kill();
    })();
    return () => { cancelled = true; kill(); };
  }, [mode]);

  return (
    <section ref={root} className={s.story} data-mode={mode} aria-labelledby="roof-story-title">
      <div className={s.pin} ref={pinRef}>
        <div className={s.canvas}>
          <picture className={s.still}>
            <source type="image/avif" srcSet="/media/roof-still-960.avif 960w, /media/roof-still-1600.avif 1600w" sizes="(min-width: 861px) 65vw, 100vw" />
            <img src="/media/roof-still-960.webp" srcSet="/media/roof-still-960.webp 960w, /media/roof-still-1600.webp 1600w" sizes="(min-width: 861px) 65vw, 100vw"
              width={1600} height={1000} loading="lazy" decoding="async"
              alt="Two rows of solar panels on a roof, drawn in 3D. Dust has settled on the panels; the yellow cleaning carriages wait at the dock end of each rail." />
          </picture>
          {mode === "scroll" && <div className={s.live}><RoofScene progress={progress} invalidateRef={invalidateRef} /></div>}
          <div className={s.grid} aria-hidden />
        </div>
        <div className={s.copy}>
          <h2 id="roof-story-title" className={s.kicker}>From the wiring sheet to the roof</h2>
          <ol className={s.beats}>
            {BEATS.map((b, i) => (
              <li key={b.k} className={s.beat} data-active={mode !== "scroll" || i === beat ? "true" : "false"}>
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
