"use client";
// The Nexify dock, built from code (no model file): one row of panels on a
// tilted frame, two rails, the brush carriage, and the dock at the end with
// its sensor head and the clean/twin reference cells. Shared by the home hero
// and the product viewer. Everything animatable is driven by a `State` ref,
// so the scene never re-renders React to move.
import { useFrame } from "@react-three/fiber";
import { useMemo, useRef, type MutableRefObject } from "react";
import * as THREE from "three";

export const PANELS = 4;
export const PW = 1.0;     // panel width along the row (m)
export const PH = 1.7;     // panel height up the slope (m)
export const GAP = 0.03;
export const TILT = (19 * Math.PI) / 180;
export const ROW = PANELS * (PW + GAP) - GAP;
export const X0 = -ROW / 2;            // left end of the row
export const X1 = ROW / 2;             // right end, the dock side
export const PARK = X1 + 0.22;         // carriage parking spot on the dock
export const STRIPS = 10;              // dust strips per panel

export type State = {
  dust: number;        // 0..1 dust on the panels
  carriage: number;    // carriage x in metres
  brushOn: boolean;
  explode: number;     // 0..1 parts pulled apart (product viewer)
  twinDim: number;     // 0..1 how dim the twin cell is
};
export const initialState = (): State => ({ dust: 0.55, carriage: 0.15, brushOn: false, explode: 0, twinDim: 0.6 });

const clamp01 = (x: number) => Math.min(1, Math.max(0, x));

export function useCellTexture() {
  return useMemo(() => {
    const c = document.createElement("canvas");
    c.width = 256; c.height = 432;
    const g = c.getContext("2d")!;
    g.fillStyle = "#c9d1df"; g.fillRect(0, 0, 256, 432);
    const cols = 6, rows = 10, cw = 256 / cols, ch = 432 / rows;
    for (let y = 0; y < rows; y++) for (let x = 0; x < cols; x++) {
      const px = x * cw + 1.5, py = y * ch + 1.5, w = cw - 3, h = ch - 3;
      const grad = g.createLinearGradient(px, py, px + w, py + h);
      grad.addColorStop(0, "#1d3a88"); grad.addColorStop(1, "#11275f");
      g.fillStyle = grad;
      // pseudo-square mono cell with clipped corners
      const k = 4;
      g.beginPath();
      g.moveTo(px + k, py); g.lineTo(px + w - k, py); g.lineTo(px + w, py + k); g.lineTo(px + w, py + h - k);
      g.lineTo(px + w - k, py + h); g.lineTo(px + k, py + h); g.lineTo(px, py + h - k); g.lineTo(px, py + k); g.closePath();
      g.fill();
      g.fillStyle = "rgba(205,214,232,0.5)";
      for (let b = 1; b <= 3; b++) g.fillRect(px, py + (b * h) / 4, w, 1);
    }
    const t = new THREE.CanvasTexture(c);
    t.colorSpace = THREE.SRGBColorSpace;
    t.anisotropy = 4;
    return t;
  }, []);
}

/** Speckled dust: warm grains with alpha, tiled across the glass. */
export function useDustTexture() {
  return useMemo(() => {
    const c = document.createElement("canvas");
    c.width = 128; c.height = 128;
    const g = c.getContext("2d")!;
    let seed = 7;
    const rnd = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
    g.fillStyle = "rgba(196,158,92,0.55)"; g.fillRect(0, 0, 128, 128);
    for (let i = 0; i < 1400; i++) {
      const a = 0.15 + rnd() * 0.5;
      g.fillStyle = rnd() > 0.5 ? `rgba(160,120,60,${a})` : `rgba(225,196,140,${a})`;
      g.fillRect(rnd() * 128, rnd() * 128, 1 + rnd() * 1.6, 1 + rnd() * 1.6);
    }
    const t = new THREE.CanvasTexture(c);
    t.wrapS = t.wrapT = THREE.RepeatWrapping;
    t.repeat.set(1, 1.6);
    t.colorSpace = THREE.SRGBColorSpace;
    return t;
  }, []);
}

type S = MutableRefObject<State>;

function Panel({ index, state, cellTex, dustTex }: { index: number; state: S; cellTex: THREE.Texture; dustTex: THREE.Texture }) {
  const x = X0 + PW / 2 + index * (PW + GAP);
  const mats = useRef<(THREE.MeshBasicMaterial | null)[]>([]);
  const stripW = PW / STRIPS;
  useFrame(() => {
    const st = state.current;
    for (let k = 0; k < STRIPS; k++) {
      const m = mats.current[k];
      if (!m) continue;
      const sx = x - PW / 2 + (k + 0.5) * stripW;
      // Strips the carriage has already passed (to its right) are clean.
      const cleaned = sx > st.carriage ? 1 : 0;
      m.opacity = 0.85 * st.dust * (1 - cleaned * (st.brushOn || st.carriage < PARK - 0.05 ? 1 : 0));
    }
  });
  return (
    <group position={[x, 0, 0]}>
      <mesh castShadow receiveShadow>
        <boxGeometry args={[PW, 0.035, PH]} />
        <meshStandardMaterial attach="material-0" color="#b9c2d2" metalness={0.8} roughness={0.35} />
        <meshStandardMaterial attach="material-1" color="#b9c2d2" metalness={0.8} roughness={0.35} />
        <meshPhysicalMaterial attach="material-2" map={cellTex} roughness={0.18} metalness={0.2} clearcoat={1} clearcoatRoughness={0.08} />
        <meshStandardMaterial attach="material-3" color="#2b2f38" />
        <meshStandardMaterial attach="material-4" color="#b9c2d2" metalness={0.8} roughness={0.35} />
        <meshStandardMaterial attach="material-5" color="#b9c2d2" metalness={0.8} roughness={0.35} />
      </mesh>
      {Array.from({ length: STRIPS }, (_, k) => (
        <mesh key={k} position={[-PW / 2 + (k + 0.5) * stripW, 0.02, 0]} rotation={[-Math.PI / 2, 0, 0]}>
          <planeGeometry args={[stripW, PH * 0.98]} />
          <meshBasicMaterial ref={(m) => { mats.current[k] = m; }} map={dustTex} transparent opacity={0} depthWrite={false} />
        </mesh>
      ))}
    </group>
  );
}

const aluminium = { color: "#c3cad6", metalness: 0.85, roughness: 0.32 } as const;

function Rails({ state }: { state: S }) {
  const top = useRef<THREE.Group>(null);
  const bottom = useRef<THREE.Group>(null);
  useFrame(() => {
    const e = state.current.explode;
    if (top.current) top.current.position.z = -PH / 2 - 0.06 - e * 0.35;
    if (bottom.current) bottom.current.position.z = PH / 2 + 0.06 + e * 0.35;
  });
  const len = ROW + 0.7;
  return (
    <>
      {[top, bottom].map((r, i) => (
        <group key={i} ref={r} position={[0.25, 0.02, 0]}>
          <mesh castShadow receiveShadow><boxGeometry args={[len, 0.06, 0.05]} /><meshStandardMaterial {...aluminium} /></mesh>
          <mesh position={[0, 0.035, 0]}><boxGeometry args={[len, 0.008, 0.02]} /><meshStandardMaterial color="#8b94a6" metalness={0.6} roughness={0.5} /></mesh>
        </group>
      ))}
    </>
  );
}

function Carriage({ state }: { state: S }) {
  const ref = useRef<THREE.Group>(null);
  const brush = useRef<THREE.Mesh>(null);
  const brushG = useRef<THREE.Group>(null);
  const cover = useRef<THREE.Mesh>(null);
  useFrame((_, dt) => {
    const st = state.current;
    if (ref.current) ref.current.position.x = st.carriage;
    if (cover.current) cover.current.position.y = 0.16 + st.explode * 0.45;
    if (brushG.current) brushG.current.position.y = 0.06 + st.explode * 0.12;
    if (brush.current && st.brushOn) brush.current.rotation.y += Math.min(dt, 0.05) * 16;
  });
  const span = PH + 0.3;
  return (
    <group ref={ref} position={[PARK, 0.0, 0]}>
      <mesh ref={cover} castShadow position={[0, 0.16, 0]}>
        <boxGeometry args={[0.2, 0.1, span]} />
        <meshStandardMaterial color="#f2a900" roughness={0.42} metalness={0.05} />
      </mesh>
      <group ref={brushG} position={[0, 0.06, 0]} rotation={[Math.PI / 2, 0, 0]}>
        <mesh ref={brush}>
          <cylinderGeometry args={[0.055, 0.055, span - 0.12, 14]} />
          <meshStandardMaterial color="#e7ebf3" roughness={0.95} />
        </mesh>
      </group>
      {[-1, 1].map((s) => (
        <mesh key={s} castShadow position={[0, 0.08, s * (span / 2 - 0.02)]}>
          <boxGeometry args={[0.24, 0.14, 0.09]} />
          <meshStandardMaterial color="#1b2233" roughness={0.6} />
        </mesh>
      ))}
    </group>
  );
}

/** Dock at the dock end: sensor head with the clean + twin cells, controller box below. */
function Dock({ state }: { state: S }) {
  const head = useRef<THREE.Group>(null);
  const twin = useRef<THREE.MeshStandardMaterial>(null);
  const box = useRef<THREE.Group>(null);
  useFrame(() => {
    const st = state.current;
    if (head.current) head.current.position.y = 0.09 + st.explode * 0.55;
    if (box.current) box.current.position.x = X1 + 0.62 + st.explode * 0.5;
    if (twin.current) twin.current.emissiveIntensity = 0.75 * (1 - clamp01(st.twinDim));
  });
  return (
    <>
      <group ref={head} position={[X1 + 0.62, 0.09, -0.35]}>
        <mesh castShadow><boxGeometry args={[0.46, 0.12, 0.62]} /><meshStandardMaterial color="#27459a" roughness={0.5} /></mesh>
        {/* clean cell and twin cell, side by side at panel tilt */}
        <mesh position={[0, 0.065, -0.15]}><boxGeometry args={[0.32, 0.012, 0.24]} />
          <meshStandardMaterial color="#1d3a88" emissive="#f5b83a" emissiveIntensity={0.75} roughness={0.2} /></mesh>
        <mesh position={[0, 0.065, 0.15]}><boxGeometry args={[0.32, 0.012, 0.24]} />
          <meshStandardMaterial ref={twin} color="#1d3a88" emissive="#f5b83a" emissiveIntensity={0.3} roughness={0.2} /></mesh>
        <mesh position={[0.2, 0.08, 0]}><sphereGeometry args={[0.018, 10, 10]} /><meshBasicMaterial color="#5cf0a8" /></mesh>
      </group>
      <group ref={box} position={[X1 + 0.62, -0.32, 0.45]}>
        <mesh castShadow><boxGeometry args={[0.36, 0.42, 0.22]} /><meshStandardMaterial color="#d7dce5" roughness={0.6} /></mesh>
      </group>
    </>
  );
}

export const GROUND = -0.75;

function Frame() {
  // Upright legs from the roof slab to the underside of the tilted row.
  const legs: [number, number, number][] = [];
  for (const x of [X0 + 0.12, 0, X1 - 0.12]) for (const z of [-PH / 2 + 0.2, PH / 2 - 0.2]) {
    const top = -z * Math.sin(TILT) - 0.03;
    legs.push([x, z * Math.cos(TILT), top]);
  }
  return (
    <>
      {legs.map(([x, z, top], i) => (
        <mesh key={i} castShadow receiveShadow position={[x, (top + GROUND) / 2, z]}>
          <boxGeometry args={[0.05, top - GROUND, 0.05]} /><meshStandardMaterial {...aluminium} />
        </mesh>
      ))}
    </>
  );
}

export function DockModel({ state }: { state: S }) {
  const cellTex = useCellTexture();
  const dustTex = useDustTexture();
  return (
    <>
    <Frame />
    <group rotation={[TILT, 0, 0]}>
      {Array.from({ length: PANELS }, (_, i) => <Panel key={i} index={i} state={state} cellTex={cellTex} dustTex={dustTex} />)}
      <Rails state={state} />
      <Carriage state={state} />
      <Dock state={state} />
    </group>
    </>
  );
}
