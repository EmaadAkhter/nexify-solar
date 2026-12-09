"use client";
// Home hero. The poster (a still rendered from the same scene) paints first
// and is the LCP image. On a capable device the live scene loads when the
// browser is idle and fades in only after its first frame is drawn, so the
// frame is never empty. Slow frames or a lost WebGL context put the poster back.
import dynamic from "next/dynamic";
import Link from "next/link";
import { useCallback, useEffect, useRef, useState } from "react";
import { canRun3D, onIdle } from "./three/capable";
import type { Tick } from "./three/HeroScene";
import h from "./hero.module.css";

const HeroScene = dynamic(() => import("./three/HeroScene"), { ssr: false });

const STAGES = [
  { verdict: "Clean", note: "Output matches what the clean cell says the sun can give." },
  { verdict: "Dust building", note: "The twin cell is dimming. The clean cell and sky data are not." },
  { verdict: "Dust: clean at dusk", note: "Two sources agree the light is normal, so the panels are to blame." },
  { verdict: "Cleaning, dry pass", note: "Brush out and back. Mist only if dust sticks." },
  { verdict: "Recovered", note: "Next morning the dock checks that output came back." },
] as const;

/** What the poster shows: the carriage half-way through its pass. */
const POSTER = { stage: 3, twin: 88 };

export function Hero() {
  const [mode, setMode] = useState<"poster" | "loading" | "live">("poster");
  const [active, setActive] = useState(true);
  const box = useRef<HTMLDivElement>(null);
  const twinRef = useRef<HTMLElement>(null);
  const verdictRef = useRef<HTMLElement>(null);
  const noteRef = useRef<HTMLParagraphElement>(null);
  const readoutRef = useRef<HTMLDivElement>(null);
  const lastStage = useRef<number>(POSTER.stage);

  const [wide, setWide] = useState(false);
  useEffect(() => {
    const mq = window.matchMedia("(min-width: 1280px)");
    setWide(mq.matches);
    const on = () => setWide(mq.matches);
    mq.addEventListener("change", on);
    return () => mq.removeEventListener("change", on);
  }, []);

  useEffect(() => {
    if (!canRun3D()) return;
    return onIdle(() => setMode("loading"));
  }, []);

  // Pause the scene when it is off screen or the tab is hidden.
  useEffect(() => {
    if (mode === "poster" || !box.current) return;
    const io = new IntersectionObserver(([e]) => setActive(e.isIntersecting && !document.hidden), { threshold: 0.05 });
    io.observe(box.current);
    const vis = () => setActive(!document.hidden);
    document.addEventListener("visibilitychange", vis);
    return () => { io.disconnect(); document.removeEventListener("visibilitychange", vis); };
  }, [mode]);

  const onTick = useCallback((t: Tick) => {
    if (twinRef.current) twinRef.current.textContent = `${Math.round(100 - t.dust * 20)}%`;
    if (t.stage !== lastStage.current) {
      lastStage.current = t.stage;
      if (verdictRef.current) verdictRef.current.textContent = STAGES[t.stage].verdict;
      if (noteRef.current) noteRef.current.textContent = STAGES[t.stage].note;
      readoutRef.current?.setAttribute("data-stage", String(t.stage));
    }
  }, []);
  const onSlow = useCallback(() => setMode("poster"), []);
  const onReady = useCallback(() => setMode("live"), []);

  return (
    <section className={h.hero} aria-labelledby="hero-title" data-mode={mode}>
      {/* Preload only the poster this viewport will show (React hoists these into <head>). */}
      <link rel="preload" as="image" type="image/avif" media="(min-width: 1280px)" imageSrcSet="/media/hero-wide-1280.avif 1280w, /media/hero-wide-1920.avif 1920w, /media/hero-wide-2560.avif 2560w" imageSizes="100vw" fetchPriority="high" />
      <link rel="preload" as="image" type="image/avif" media="(max-width: 1279.98px)" imageSrcSet="/media/hero-narrow-640.avif 640w, /media/hero-narrow-960.avif 960w, /media/hero-narrow-1280.avif 1280w" imageSizes="100vw" fetchPriority="high" />
      <div className={h.scene} ref={box}>
        <picture className={h.poster}>
          <source type="image/avif" media="(min-width: 1280px)" srcSet="/media/hero-wide-1280.avif 1280w, /media/hero-wide-1920.avif 1920w, /media/hero-wide-2560.avif 2560w" sizes="100vw" />
          <source type="image/webp" media="(min-width: 1280px)" srcSet="/media/hero-wide-1280.webp 1280w, /media/hero-wide-1920.webp 1920w, /media/hero-wide-2560.webp 2560w" sizes="100vw" />
          <source type="image/avif" srcSet="/media/hero-narrow-640.avif 640w, /media/hero-narrow-960.avif 960w, /media/hero-narrow-1280.avif 1280w" sizes="100vw" />
          <source type="image/webp" srcSet="/media/hero-narrow-640.webp 640w, /media/hero-narrow-960.webp 960w, /media/hero-narrow-1280.webp 1280w" sizes="100vw" />
          <img src="/media/hero-narrow-960.webp" width={1280} height={960} fetchPriority="high" decoding="async"
            alt="The Nexify robot on a rooftop at sunset: a solar panel on its frame, the white brush carriage part-way along the rails, the glass it has passed clean and the rest still dusty, and the dock it parks in at the end of the rails." />
        </picture>
        {mode !== "poster" && (
          <div className={h.canvas}>
            <HeroScene active={active} onTick={onTick} onSlow={onSlow} onReady={onReady} wide={wide} />
          </div>
        )}
      </div>
      <div className={h.scrim} aria-hidden />

      <div className={`wrap ${h.inner}`}>
        <div className={h.copy}>
          <h1 id="hero-title" className={h.title}>Find out why a solar roof is making less, and clean it only when it&rsquo;s dust.</h1>
          <p className={h.lead}>
            For installers and O&amp;M teams in India. One dock per roof checks the panels against its own clean reference
            cell. When output drops, it tells you whether it&rsquo;s dust, shade, wiring or just cloud. If it&rsquo;s dust, a
            brush on rails cleans the panels that evening.
          </p>
          <div className={h.ctas}>
            <Link href="/pilot" className="btn btn-primary">Plan a 10-roof pilot</Link>
            <Link href="/console" className="btn btn-quiet on-night">See the demo fleet</Link>
          </div>
          <p className={h.fact}>
            <span className={h.factNum}>0.37%</span>
            <span>of a panel&rsquo;s output is lost for every day it goes uncleaned.
              <small> Valerino et al., Solar Energy, 2020 (IIT Gandhinagar).</small></span>
          </p>
        </div>

        <div className={h.readout} ref={readoutRef} data-stage={POSTER.stage} aria-hidden>
          <p className={h.readHead}><span className={h.led} />Dock readout <em>simulated</em></p>
          <dl>
            <div><dt>Clean cell</dt><dd>842 W/m²</dd></div>
            <div><dt>Twin cell</dt><dd><b ref={twinRef}>{POSTER.twin}%</b> of clean</dd></div>
          </dl>
          <p className={h.verdict}><b ref={verdictRef}>{STAGES[POSTER.stage].verdict}</b></p>
          <p className={h.note} ref={noteRef}>{STAGES[POSTER.stage].note}</p>
        </div>
      </div>
    </section>
  );
}
