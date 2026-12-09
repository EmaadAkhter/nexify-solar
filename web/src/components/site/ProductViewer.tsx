"use client";
// Turn the robot over (the Fusion 360 model). A still is always there first; on capable devices the
// live model replaces it when the browser is idle. The two buttons work in
// both: without 3D they switch between the assembled and the pulled-apart still.
import dynamic from "next/dynamic";
import { useCallback, useEffect, useRef, useState } from "react";
import { canRun3D, onIdle } from "./three/capable";
import type { View } from "./three/ProductScene";
import v from "./viewer.module.css";

const ProductScene = dynamic(() => import("./three/ProductScene"), { ssr: false });
const STEP = Math.PI / 4;

export function ProductViewer() {
  const [mode, setMode] = useState<"poster" | "loading" | "live">("poster");
  const [explode, setExplode] = useState(false);
  const view = useRef<View>({ yaw: 0.7, explode: false });
  const drag = useRef<{ x: number; yaw: number } | null>(null);
  const [tick, force] = useState(0);

  useEffect(() => { if (canRun3D()) return onIdle(() => setMode("loading")); }, []);
  useEffect(() => { view.current.explode = explode; force((n) => n + 1); }, [explode]);

  const turn = (d: number) => { view.current.yaw += d; force((n) => n + 1); };
  const onSlow = useCallback(() => setMode("poster"), []);
  const onReady = useCallback(() => setMode("live"), []);

  return (
    <figure className={v.viewer} data-mode={mode}>
      <link rel="preload" as="image" type="image/avif" imageSrcSet="/media/dock-whole-800.avif 800w, /media/dock-whole-1400.avif 1400w" imageSizes="(min-width: 1024px) 720px, 100vw" fetchPriority="high" />
      <div
        className={v.stage}
        onPointerDown={(e) => { if (mode !== "live") return; drag.current = { x: e.clientX, yaw: view.current.yaw }; e.currentTarget.setPointerCapture(e.pointerId); }}
        onPointerMove={(e) => { if (!drag.current) return; view.current.yaw = drag.current.yaw - (e.clientX - drag.current.x) * 0.01; force((n) => n + 1); }}
        onPointerUp={() => { drag.current = null; }}
        onPointerCancel={() => { drag.current = null; }}
      >
        <picture className={v.poster}>
          <source type="image/avif" srcSet={explode ? "/media/dock-parts-800.avif 800w, /media/dock-parts-1400.avif 1400w" : "/media/dock-whole-800.avif 800w, /media/dock-whole-1400.avif 1400w"} sizes="(min-width: 1024px) 720px, 100vw" />
          <img
            src={explode ? "/media/dock-parts-800.webp" : "/media/dock-whole-800.webp"}
            srcSet={explode ? "/media/dock-parts-800.webp 800w, /media/dock-parts-1400.webp 1400w" : "/media/dock-whole-800.webp 800w, /media/dock-whole-1400.webp 1400w"}
            sizes="(min-width: 1024px) 720px, 100vw" width={1400} height={1050} decoding="async" fetchPriority="high"
            alt={explode
              ? "The robot pulled apart: the carriage cover lifted to show the orange roller brush and its drive, the clean and twin reference cells raised, and the dock cover lifted off the mechanism the carriage parks on."
              : "The robot assembled on its test frame: a solar panel between two aluminium rails, the white brush carriage across the panel, the plate with the clean and twin reference cells, and the dock at the end of the rails with its own panel on top."}
          />
        </picture>
        {mode !== "poster" && <div className={v.canvas}><ProductScene view={view} onSlow={onSlow} onReady={onReady} tick={tick} /></div>}
      </div>
      <div className={v.controls}>
        <button type="button" className="btn btn-quiet" aria-pressed={explode} onClick={() => setExplode((x) => !x)}>
          {explode ? "Put the parts back together" : "Pull the parts apart"}
        </button>
        {mode === "live" && (
          <span className={v.turn}>
            <button type="button" className="btn btn-quiet" onClick={() => turn(-STEP)} aria-label="Turn the robot left">←</button>
            <button type="button" className="btn btn-quiet" onClick={() => turn(STEP)} aria-label="Turn the robot right">→</button>
          </span>
        )}
      </div>
      <figcaption className={v.caption}>
        3D model from our Fusion 360 assembly, not a photo. {mode === "live" ? "Drag or use the arrows to turn it." : ""}
      </figcaption>
    </figure>
  );
}
