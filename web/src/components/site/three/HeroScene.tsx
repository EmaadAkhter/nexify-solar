"use client";
// Home hero: the robot (from the Fusion 360 assembly) on a rooftop at golden hour, running its loop.
// Dust settles, the twin cell dims, the carriage sweeps, output recovers.
// Loaded only on capable devices, after the poster has painted (see Hero.tsx).
import { Canvas, useFrame, useThree } from "@react-three/fiber";
import { Suspense, useEffect, useMemo, useRef } from "react";
import * as THREE from "three";
import { DockModel, END, GROUND, PARK, StudioLight, initialState, type State } from "./model";

export const LOOP_S = 16;

const clamp01 = (x: number) => Math.min(1, Math.max(0, x));
const ease = (a: number, b: number, x: number) => { const t = clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); };
const lerp = (a: number, b: number, t: number) => a + (b - a) * t;

export type Tick = { phase: number; dust: number; stage: 0 | 1 | 2 | 3 | 4 };

/** Where the loop is at phase p (0..1). Pure, so the poster can use it too. */
export function loopState(p: number, st: State): Tick["stage"] {
  const out = ease(0.47, 0.68, p);           // outward pass, cleaning
  const back = ease(0.7, 0.8, p);            // return to the dock
  const dustUp = ease(0.02, 0.4, p);
  st.dust = p < 0.68 ? lerp(0.04, 0.62, dustUp) : 0;
  st.twinDim = p < 0.68 ? dustUp * 0.7 : 0;
  st.carriage = p < 0.69 ? lerp(PARK, END, out) : lerp(END, PARK, back);
  st.brushOn = p > 0.47 && p < 0.68;
  st.explode = 0;
  if (p < 0.12) return 0;      // clean
  if (p < 0.4) return 1;       // dust building
  if (p < 0.47) return 2;      // verdict: dust, clean at dusk
  if (p < 0.8) return 3;       // cleaning
  return 4;                    // recovered
}

function Driver({ state, still, onTick, onSlow, onReady, wide }: {
  state: React.MutableRefObject<State>; still?: number; wide?: boolean;
  onTick?: (t: Tick) => void; onSlow?: () => void; onReady?: () => void;
}) {
  const clock = useRef(0);
  const frames = useRef<number[]>([]);
  const lastTick = useRef(0);
  const ready = useRef(false);
  const { camera, gl, size } = useThree();
  const forced = wide;
  const look = useMemo(() => new THREE.Vector3(-0.55, -0.25, 0), []);

  useEffect(() => {
    const el = gl.domElement;
    const lost = (e: Event) => { e.preventDefault(); onSlow?.(); };
    el.addEventListener("webglcontextlost", lost);
    return () => el.removeEventListener("webglcontextlost", lost);
  }, [gl, onSlow]);

  useFrame((_, dt) => {
    if (still === undefined) {
      clock.current += Math.min(dt, 0.1);
      // Watch the frame rate once the scene has settled: if the device can't keep up, go
      // back to the poster. The median, not the mean, so one-off stalls (shader
      // compiles when the model and its lighting first appear, a tab switch) don't
      // count as a slow device.
      // The first 60 frames are skipped (model upload, shadow maps, the page still
      // loading around it); only a median under 15 fps over the next 120 counts.
      const f = frames.current;
      if (f.length < 180) {
        f.push(dt);
        if (f.length === 180) {
          const steady = f.slice(60).sort((a, b) => a - b);
          const median = steady[steady.length >> 1];
          if (median > 1 / 15) {
            console.info(`[nexify] 3D hero off: ${Math.round(1 / median)} fps on this machine.`);
            onSlow?.();
          }
        }
      }
    }
    const p = still ?? (clock.current % LOOP_S) / LOOP_S;
    const stage = loopState(p, state.current);
    const t = still ?? clock.current;
    // Wide frames keep the row to the right of the headline; narrow frames centre it.
    // The page says which framing its poster uses; the /render tool decides by aspect.
    const narrow = forced === undefined ? size.width / Math.max(1, size.height) < 1.5 : !forced;
    look.set(narrow ? 0.55 : -2.3, narrow ? 0.15 : 0.15, 0);
    const az = -0.42 + Math.sin(t * 0.18) * 0.05;
    const r = narrow ? 7.2 : 10.2;
    camera.position.set(Math.sin(az) * r + (narrow ? 0.2 : -0.6), 2.6 + Math.sin(t * 0.13) * 0.05, Math.cos(az) * r);
    camera.lookAt(look);
    if (onTick && (still !== undefined || clock.current - lastTick.current > 0.2)) {
      lastTick.current = clock.current;
      onTick({ phase: p, dust: state.current.dust, stage });
    }
    if (!ready.current) { ready.current = true; requestAnimationFrame(() => onReady?.()); }
  });
  return null;
}

export default function HeroScene({ active = true, still, onTick, onSlow, onReady, wide }: {
  active?: boolean; still?: number; onTick?: (t: Tick) => void; onSlow?: () => void; onReady?: () => void; wide?: boolean;
}) {
  const state = useRef<State>(initialState());
  return (
    <Canvas
      frameloop={active ? "always" : "never"}
      shadows
      dpr={still !== undefined ? 2 : [1, 1.75]}
      camera={{ fov: 30, near: 0.1, far: 60, position: [3, 1.8, 4.4] }}
      gl={{ antialias: true, alpha: true, powerPreference: "high-performance", preserveDrawingBuffer: still !== undefined }}
      aria-hidden
    >
      <hemisphereLight args={["#ffe2b8", "#3b342b", 0.9]} />
      <ambientLight intensity={0.35} color="#f0e2cc" />
      {/* low evening sun from the right and behind */}
      <directionalLight castShadow position={[5, 3.2, -2.5]} intensity={3.2} color="#ffc27a"
        shadow-mapSize={[1024, 1024]} shadow-camera-left={-4} shadow-camera-right={4} shadow-camera-top={4} shadow-camera-bottom={-4} shadow-bias={-0.0004} />
      <directionalLight position={[-4, 2.5, 4]} intensity={0.45} color="#e6d6bf" />
      {/* roof slab and parapet */}
      <mesh receiveShadow rotation={[-Math.PI / 2, 0, 0]} position={[0, GROUND, 0]}>
        <planeGeometry args={[14, 9]} />
        <meshStandardMaterial color="#6b6f78" roughness={0.95} />
      </mesh>
      <mesh receiveShadow castShadow position={[0, GROUND + 0.28, -2.6]}>
        <boxGeometry args={[14, 0.56, 0.22]} />
        <meshStandardMaterial color="#7a7e88" roughness={0.9} />
      </mesh>
      <fog attach="fog" args={["#201e1b", 9, 20]} />
      {/* The driver mounts with the model, so the first frame it reports has the robot in it. */}
      <Suspense fallback={null}>
        <StudioLight intensity={0.45} />
        <DockModel state={state} />
        <Driver state={state} still={still} onTick={onTick} onSlow={onSlow} onReady={onReady} wide={wide} />
      </Suspense>
    </Canvas>
  );
}
