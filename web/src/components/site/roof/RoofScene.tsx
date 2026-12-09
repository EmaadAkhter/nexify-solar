"use client";
// The roof, built from code (no model file): a plan drawing that lifts into
// a 3D rooftop as the reader scrolls. `progress` (0..1) drives everything:
//   0.00–0.30  plan: top-down, edges only, like the wiring sheet
//   0.30–0.55  the camera tilts, faces fill in, panels rise to their tilt
//   0.55–0.75  dust settles; the twin cell dims, the clean cell does not
//   0.75–1.00  the carriage runs the rail and the dust goes with it
import { Canvas, useFrame, useThree } from "@react-three/fiber";
import { useMemo, useRef, type MutableRefObject } from "react";
import * as THREE from "three";

const ROWS = 2, PER_ROW = 6;
const PW = 1.9, PD = 1.15, GAP = 0.12;       // panel width, depth, gap (m-ish)
const ROW_GAP = 2.2;
const TILT = (18 * Math.PI) / 180;
const X0 = -((PER_ROW * (PW + GAP)) / 2) + PW / 2;
const RAIL_X0 = X0 - PW / 2 - 0.5, RAIL_X1 = -X0 + PW / 2 + 0.25;

const clamp01 = (x: number) => Math.min(1, Math.max(0, x));
const ease = (a: number, b: number, x: number) => { const t = clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); };
const lerp = (a: number, b: number, t: number) => a + (b - a) * t;

/** Monocrystalline cell texture: blue cells, silver busbars. Drawn once. */
function useCellTexture() {
  return useMemo(() => {
    const c = document.createElement("canvas");
    c.width = 384; c.height = 256;
    const g = c.getContext("2d")!;
    g.fillStyle = "#c8d0de"; g.fillRect(0, 0, 384, 256);
    const cw = 384 / 6, ch = 256 / 4;
    for (let y = 0; y < 4; y++) for (let x = 0; x < 6; x++) {
      const px = x * cw + 2, py = y * ch + 2;
      const grad = g.createLinearGradient(px, py, px + cw, py + ch);
      grad.addColorStop(0, "#1f3c8c"); grad.addColorStop(1, "#142a66");
      g.fillStyle = grad; g.fillRect(px, py, cw - 4, ch - 4);
      g.fillStyle = "rgba(200,210,230,0.55)";
      for (let k = 1; k <= 3; k++) g.fillRect(px + (k * (cw - 4)) / 4, py, 1.2, ch - 4);
    }
    const t = new THREE.CanvasTexture(c);
    t.colorSpace = THREE.SRGBColorSpace;
    t.anisotropy = 4;
    return t;
  }, []);
}

type P = MutableRefObject<number>;

function Panel({ x, z, index, progress, tex }: { x: number; z: number; index: number; progress: P; tex: THREE.Texture }) {
  const pivot = useRef<THREE.Group>(null);
  const face = useRef<THREE.MeshStandardMaterial>(null);
  const dust = useRef<THREE.MeshBasicMaterial>(null);
  const edge = useRef<THREE.LineBasicMaterial>(null);
  const geo = useMemo(() => new THREE.BoxGeometry(PW, 0.05, PD), []);
  const edges = useMemo(() => new THREE.EdgesGeometry(geo), [geo]);
  const order = index / (ROWS * PER_ROW);

  useFrame(() => {
    const p = progress.current;
    const rise = ease(0.32 + order * 0.12, 0.5 + order * 0.08, p);       // panels lift one after another
    if (pivot.current) { pivot.current.rotation.x = -TILT * rise; pivot.current.position.y = 0.18 + 0.32 * rise; }
    if (face.current) face.current.opacity = ease(0.3, 0.48, p);
    if (edge.current) edge.current.opacity = lerp(1, 0.35, ease(0.3, 0.5, p));
    // Dust settles 0.55–0.72; the carriage clears it as it passes 0.78–0.95.
    const carriageX = lerp(RAIL_X1, RAIL_X0, ease(0.78, 0.88, p));   // dust goes on the way out
    const passed = carriageX < x - PW / 2 ? 1 : carriageX < x + PW / 2 ? (x + PW / 2 - carriageX) / PW : 0;
    if (dust.current) dust.current.opacity = 0.6 * ease(0.5 + order * 0.06, 0.68, p) * (1 - passed);
  });

  return (
    <group position={[x, 0, z]}>
      <group ref={pivot}>
        <mesh geometry={geo} castShadow receiveShadow>
          <meshStandardMaterial ref={face} map={tex} roughness={0.35} metalness={0.25} transparent opacity={0} />
        </mesh>
        <lineSegments geometry={edges}>
          <lineBasicMaterial ref={edge} color="#a3b0cc" transparent opacity={1} />
        </lineSegments>
        <mesh position={[0, 0.032, 0]} rotation={[-Math.PI / 2, 0, 0]}>
          <planeGeometry args={[PW * 0.98, PD * 0.96]} />
          <meshBasicMaterial ref={dust} color="#c99a3c" transparent opacity={0} depthWrite={false} />
        </mesh>
      </group>
    </group>
  );
}

function Outline({ size, position, progress, color = "#a3b0cc", solid = "#24376b", from = 0.3 }:
  { size: [number, number, number]; position: [number, number, number]; progress: P; color?: string; solid?: string; from?: number }) {
  const geo = useMemo(() => new THREE.BoxGeometry(...size), [size]);
  const edges = useMemo(() => new THREE.EdgesGeometry(geo), [geo]);
  const face = useRef<THREE.MeshStandardMaterial>(null);
  useFrame(() => { if (face.current) face.current.opacity = ease(from, from + 0.18, progress.current); });
  return (
    <group position={position}>
      <mesh geometry={geo} receiveShadow castShadow>
        <meshStandardMaterial ref={face} color={solid} roughness={0.8} transparent opacity={0} />
      </mesh>
      <lineSegments geometry={edges}><lineBasicMaterial color={color} transparent opacity={0.9} /></lineSegments>
    </group>
  );
}

function Carriage({ z, progress }: { z: number; progress: P }) {
  const ref = useRef<THREE.Group>(null);
  const brush = useRef<THREE.Mesh>(null);
  useFrame((_, dt) => {
    const p = progress.current;
    // Out along the rail (0.78–0.88), back to the dock (0.88–0.97).
    const out = ease(0.78, 0.88, p), back = ease(0.88, 0.97, p);
    if (ref.current) {
      ref.current.position.x = lerp(lerp(RAIL_X1, RAIL_X0, out), RAIL_X1, back);
      const show = ease(0.36, 0.46, p);
      ref.current.visible = show > 0.01;
      ref.current.scale.setScalar(Math.max(0.01, show));
    }
    if (brush.current && out > 0 && back < 1) brush.current.rotation.x += dt * 14;
  });
  return (
    <group ref={ref} position={[RAIL_X1, 0.55, z]}>
      <mesh castShadow><boxGeometry args={[0.28, 0.3, PD + 0.5]} /><meshStandardMaterial color="#f2a900" roughness={0.45} /></mesh>
      <mesh ref={brush} position={[-0.2, -0.1, 0]} rotation={[0, 0, Math.PI / 2]}>
        <cylinderGeometry args={[0.09, 0.09, PD + 0.3, 12]} />
        <meshStandardMaterial color="#e8ecf5" roughness={0.9} />
      </mesh>
    </group>
  );
}

/** The two reference cells by the dock: the clean one stays bright, the twin dims with dust. */
function RefCells({ progress }: { progress: P }) {
  const twin = useRef<THREE.MeshStandardMaterial>(null);
  const clean = useRef<THREE.MeshStandardMaterial>(null);
  useFrame(() => {
    const p = progress.current;
    const dusty = ease(0.52, 0.68, p) * (1 - ease(0.84, 0.9, p));
    const on = ease(0.3, 0.45, p);
    if (clean.current) { clean.current.emissiveIntensity = 0.9 * on; clean.current.opacity = on; }
    if (twin.current) { twin.current.emissiveIntensity = (0.9 - 0.65 * dusty) * on; twin.current.opacity = on; }
  });
  const x = RAIL_X1 + 1.2;
  return (
    <group position={[x, 0.5, -ROW_GAP / 2]}>
      <mesh position={[0, 0, -0.35]}><boxGeometry args={[0.45, 0.05, 0.45]} />
        <meshStandardMaterial ref={clean} color="#1f3c8c" emissive="#f5b83a" emissiveIntensity={0} transparent opacity={0} /></mesh>
      <mesh position={[0, 0, 0.35]}><boxGeometry args={[0.45, 0.05, 0.45]} />
        <meshStandardMaterial ref={twin} color="#1f3c8c" emissive="#f5b83a" emissiveIntensity={0} transparent opacity={0} /></mesh>
    </group>
  );
}

function CameraRig({ progress }: { progress: P }) {
  const { camera, invalidate } = useThree();
  const look = useMemo(() => new THREE.Vector3(0, 0, 0), []);
  const last = useRef(-1);
  useFrame(() => {
    const p = progress.current;
    const t = ease(0.25, 0.55, p);
    const orbit = lerp(0, 0.35, ease(0.5, 1, p));
    // Plan view: far away with a narrow lens, so it reads as a flat drawing.
    // Then a dolly-zoom into a normal lens as the drawing becomes a roof.
    const cam = camera as THREE.PerspectiveCamera;
    cam.fov = lerp(12, 36, t);
    const dist = lerp(78, 25, t);
    const elev = lerp(Math.PI / 2 - 0.001, 0.62, t);
    const az = lerp(0, 0.65, t) + orbit;
    cam.position.set(dist * Math.cos(elev) * Math.sin(az), dist * Math.sin(elev), dist * Math.cos(elev) * Math.cos(az));
    cam.up.set(0, 1, 0);
    look.set(lerp(0, 1.2, t), lerp(0, -0.6, t), 0);
    cam.lookAt(look);
    cam.updateProjectionMatrix();
    // Keep drawing while the carriage brush spins.
    if (p > 0.78 && p < 0.97 && Math.abs(p - last.current) > 1e-4) { last.current = p; invalidate(); }
  });
  return null;
}

function Sun({ progress }: { progress: P }) {
  const light = useRef<THREE.DirectionalLight>(null);
  useFrame(() => {
    const p = progress.current;
    if (light.current) {
      const a = lerp(-0.6, 0.9, p);
      light.current.position.set(Math.sin(a) * 14, 12, Math.cos(a) * 6);
      light.current.intensity = lerp(0.4, 2.4, ease(0.3, 0.5, p));
    }
  });
  return <directionalLight ref={light} castShadow position={[4, 12, 6]} intensity={0.4} shadow-mapSize={[1024, 1024]} color="#fff1d6" />;
}

function Roof({ progress }: { progress: P }) {
  const tex = useCellTexture();
  const panels = [];
  for (let r = 0; r < ROWS; r++)
    for (let k = 0; k < PER_ROW; k++)
      panels.push(<Panel key={`${r}-${k}`} x={X0 + k * (PW + GAP)} z={(r - 0.5) * ROW_GAP} index={r * PER_ROW + k} progress={progress} tex={tex} />);
  return (
    <group>
      <Outline size={[18, 0.3, 8.6]} position={[0.4, -0.15, 0]} progress={progress} solid="#18295a" from={0.25} />
      {panels}
      {[0, 1].map((r) => (
        <group key={r}>
          <Outline size={[RAIL_X1 - RAIL_X0 + 0.6, 0.06, 0.06]} position={[(RAIL_X0 + RAIL_X1) / 2, 0.36, (r - 0.5) * ROW_GAP - PD / 2 - 0.3]} progress={progress} solid="#8390b0" />
          <Outline size={[RAIL_X1 - RAIL_X0 + 0.6, 0.06, 0.06]} position={[(RAIL_X0 + RAIL_X1) / 2, 0.36, (r - 0.5) * ROW_GAP + PD / 2 + 0.3]} progress={progress} solid="#8390b0" />
          <Carriage z={(r - 0.5) * ROW_GAP} progress={progress} />
        </group>
      ))}
      {/* The dock: sensor head and controller at the end of the rail */}
      <Outline size={[0.7, 0.9, 1.0]} position={[RAIL_X1 + 0.55, 0.45, ROW_GAP / 2]} progress={progress} solid="#27459a" color="#f5b83a" from={0.34} />
      <RefCells progress={progress} />
    </group>
  );
}

/** Hands the parent a way to request a frame (the canvas only renders on demand). */
function Bridge({ invalidateRef }: { invalidateRef: MutableRefObject<(() => void) | null> }) {
  const invalidate = useThree((st) => st.invalidate);
  invalidateRef.current = invalidate;
  return null;
}

export default function RoofScene({ progress, invalidateRef }: { progress: P; invalidateRef: MutableRefObject<(() => void) | null> }) {
  return (
    <Canvas
      frameloop="demand"
      shadows
      dpr={[1, 2]}
      camera={{ fov: 12, near: 0.5, far: 200, position: [0, 78, 0.01] }}
      gl={{ antialias: true, alpha: true, powerPreference: "high-performance" }}
      aria-hidden
    >
      <ambientLight intensity={0.55} color="#c8d4ff" />
      <hemisphereLight args={["#bcd3ff", "#0b1531", 0.5]} />
      <Sun progress={progress} />
      <Bridge invalidateRef={invalidateRef} />
      <CameraRig progress={progress} />
      <Roof progress={progress} />
    </Canvas>
  );
}
