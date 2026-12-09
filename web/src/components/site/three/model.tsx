"use client";
// The Nexify robot, from the team's Fusion 360 assembly (SolarRobot_assembly.f3d):
// the panel on its frame, the two rails, the brush carriage, the reference cell
// plate (clean cell + twin cell) and the dock the carriage parks in.
// scripts/fusion/f3d_to_glb.py turns the .f3d into public/media/robot.glb.gz.
// Shared by the home hero and the product viewer. Everything animatable is
// driven by a `State` ref, so the scene never re-renders React to move.
import { useFrame, useThree } from "@react-three/fiber";
import { use, useEffect, useMemo, useRef, type MutableRefObject } from "react";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { RoomEnvironment } from "three/examples/jsm/environments/RoomEnvironment.js";

export const MODEL_URL = "/media/robot.glb.gz";

// Measured from the model (scripts/fusion/f3d_to_glb.py prints these), in model metres.
const GLASS = { x: -0.26, y: 0.5031, z: -0.0091, w: 0.996, h: 0.666 }; // top of the panel glass
const SLOPE = Math.asin(0.309);   // panel tilt, 18°
const NORMAL = new THREE.Vector3(0, Math.cos(SLOPE), Math.sin(SLOPE));
export const CARRIAGE_X = -0.26;  // where the carriage sits in the CAD
export const PARK = 0.65;         // carriage inside the dock
export const END = -0.74;         // far end of the rails
export const STRIPS = 10;         // dust strips across the panel

/** The model is a 1.7 m bench rig; the scenes show it at this scale. */
export const SCALE = 2.4;
export const GROUND = -0.75;

export type State = {
  dust: number;        // 0..1 dust on the panel
  carriage: number;    // carriage x in model metres
  brushOn: boolean;
  explode: number;     // 0..1 parts pulled apart (product viewer)
  twinDim: number;     // 0..1 how dim the twin cell is
};
export const initialState = (): State => ({ dust: 0.55, carriage: CARRIAGE_X, brushOn: false, explode: 0, twinDim: 0.6 });

const clamp01 = (x: number) => Math.min(1, Math.max(0, x));

// One fetch per page. The file is gzipped by the build script and unpacked
// here with the browser's own DecompressionStream (no WebAssembly decoder, so
// the CSP needs nothing extra).
let pending: Promise<THREE.Group> | null = null;
export function loadRobot(): Promise<THREE.Group> {
  pending ??= (async () => {
    const res = await fetch(MODEL_URL);
    if (!res.ok) throw new Error(`model ${res.status}`);
    let buf = await res.arrayBuffer();
    // If a host already undid the gzip (Content-Encoding), the bytes are the GLB itself.
    const head = new Uint8Array(buf, 0, 2);
    if (head[0] === 0x1f && head[1] === 0x8b) {
      buf = await new Response(new Blob([buf]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer();
    }
    const gltf = await new GLTFLoader().parseAsync(buf, "");
    const root = gltf.scene;
    root.traverse((o) => {
      const m = o as THREE.Mesh;
      if (m.isMesh) { m.castShadow = true; m.receiveShadow = true; }
    });
    return root;
  })();
  pending.catch(() => { pending = null; });
  return pending;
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
    t.repeat.set(0.4, 0.7);
    t.colorSpace = THREE.SRGBColorSpace;
    return t;
  }, []);
}

type S = MutableRefObject<State>;

/** Dust strips on the glass. A strip the carriage has passed is clean. */
function Dust({ state }: { state: S }) {
  const tex = useDustTexture();
  const mats = useRef<(THREE.MeshBasicMaterial | null)[]>([]);
  const sw = GLASS.w / STRIPS;
  useFrame(() => {
    const st = state.current;
    for (let k = 0; k < STRIPS; k++) {
      const m = mats.current[k];
      if (!m) continue;
      const sx = GLASS.x - GLASS.w / 2 + (k + 0.5) * sw;
      // The carriage runs from the dock (right) outwards: strips to its right are done.
      const cleaned = st.brushOn && sx > st.carriage ? 1 : 0;
      m.opacity = 0.85 * st.dust * (1 - cleaned);
    }
  });
  return (
    <group position={[GLASS.x, GLASS.y + 0.002, GLASS.z]} rotation={[SLOPE, 0, 0]}>
      {Array.from({ length: STRIPS }, (_, k) => (
        <mesh key={k} position={[-GLASS.w / 2 + (k + 0.5) * sw, 0, 0]} rotation={[-Math.PI / 2, 0, 0]}>
          <planeGeometry args={[sw, GLASS.h * 0.98]} />
          <meshBasicMaterial ref={(m) => { mats.current[k] = m; }} map={tex} transparent opacity={0} depthWrite={false} />
        </mesh>
      ))}
    </group>
  );
}

type Parts = {
  root: THREE.Group;
  carriage: THREE.Object3D; cover: THREE.Object3D; drive: THREE.Object3D;
  brush: THREE.Object3D; brushBase: THREE.Quaternion;
  dockCover: THREE.Object3D; refplate: THREE.Object3D[];
  twin: THREE.MeshStandardMaterial | null; clean: THREE.MeshStandardMaterial | null;
};

function useParts(source: THREE.Group): Parts {
  return useMemo(() => {
    const root = source.clone(true);
    const get = (n: string) => root.getObjectByName(n) ?? new THREE.Object3D();
    const cellMat = (n: string) => {
      const mesh = root.getObjectByName(n + "_mesh") as THREE.Mesh | undefined;
      if (!mesh) return null;
      const m = (mesh.material as THREE.MeshStandardMaterial).clone();
      m.emissive = new THREE.Color("#f5b83a");
      mesh.material = m;
      return m;
    };
    const brush = get("brush");
    // Cells and their plate rise together when pulled apart; remember where they started.
    const refplate = ["refplate", "cell_twin", "cell_clean"].map(get);
    for (const o of [...refplate, get("carriage_cover"), get("carriage_drive"), get("dock_cover")]) o.userData.base = o.position.clone();
    return {
      root, carriage: get("carriage"), cover: get("carriage_cover"), drive: get("carriage_drive"),
      brush, brushBase: brush.quaternion.clone(), dockCover: get("dock_cover"), refplate,
      twin: cellMat("cell_twin"), clean: cellMat("cell_clean"),
    };
  }, [source]);
}

/**
 * A soft studio reflection for the metal parts. Without one, metallic
 * materials have nothing to reflect and render near-black. Built in code
 * (no HDR file to fetch).
 */
export function StudioLight({ intensity = 1 }: { intensity?: number }) {
  const { gl, scene } = useThree();
  useEffect(() => {
    const pm = new THREE.PMREMGenerator(gl);
    const env = pm.fromScene(new RoomEnvironment(), 0.04).texture;
    scene.environment = env;
    scene.environmentIntensity = intensity;
    pm.dispose();
    return () => { scene.environment = null; env.dispose(); };
  }, [gl, scene, intensity]);
  return null;
}

const spin = new THREE.Quaternion();
const Y = new THREE.Vector3(0, 1, 0);

export function DockModel({ state }: { state: S }) {
  const parts = useParts(use(loadRobot()));
  const angle = useRef(0);
  useFrame((_, dt) => {
    const st = state.current;
    const e = st.explode;
    parts.carriage.position.x = st.carriage;
    const lift = (o: THREE.Object3D, d: number, up: THREE.Vector3) => {
      const b = o.userData.base as THREE.Vector3 | undefined;
      if (b) o.position.copy(b).addScaledVector(up, d * e);
    };
    // Straight up, in steps, so no part passes through another from any side.
    lift(parts.cover, 0.34, Y);
    lift(parts.drive, 0.16, Y);
    lift(parts.dockCover, 0.46, Y);
    for (const o of parts.refplate) lift(o, 0.1, NORMAL);
    if (st.brushOn) angle.current += Math.min(dt, 0.05) * 16;
    parts.brush.quaternion.copy(parts.brushBase).multiply(spin.setFromAxisAngle(Y, angle.current));
    if (parts.twin) parts.twin.emissiveIntensity = 0.6 * (1 - clamp01(st.twinDim));
    if (parts.clean) parts.clean.emissiveIntensity = 0.6;
  });
  return (
    <group position={[0, GROUND, 0]} scale={SCALE}>
      <primitive object={parts.root} />
      <Dust state={state} />
    </group>
  );
}
