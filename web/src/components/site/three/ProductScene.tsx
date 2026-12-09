"use client";
// Product page: the dock on its own, to turn over and pull apart.
// Renders on demand: a frame is drawn only while something is moving.
import { Canvas, useFrame, useThree } from "@react-three/fiber";
import { Suspense, useEffect, useMemo, useRef } from "react";
import * as THREE from "three";
import { CARRIAGE_X, DockModel, GROUND, initialState, type State } from "./model";

export type View = { yaw: number; explode: boolean };

function Rig({ view, state, onSlow, onReady, tick }: {
  view: React.MutableRefObject<View>; state: React.MutableRefObject<State>; onSlow?: () => void; onReady?: () => void; tick: number;
}) {
  const { camera, gl, invalidate } = useThree();
  useEffect(() => { invalidate(); }, [tick, invalidate]);
  const yaw = useRef(view.current.yaw);
  const look = useMemo(() => new THREE.Vector3(0, 0.05, 0), []);
  const ready = useRef(false);
  useEffect(() => {
    const el = gl.domElement;
    const lost = (e: Event) => { e.preventDefault(); onSlow?.(); };
    el.addEventListener("webglcontextlost", lost);
    return () => el.removeEventListener("webglcontextlost", lost);
  }, [gl, onSlow]);
  useFrame((_, dt) => {
    const v = view.current, st = state.current;
    const k = 1 - Math.exp(-dt * 6);
    yaw.current += (v.yaw - yaw.current) * k;
    st.explode += ((v.explode ? 1 : 0) - st.explode) * k;
    const moving = Math.abs(v.yaw - yaw.current) > 1e-3 || Math.abs((v.explode ? 1 : 0) - st.explode) > 1e-3;
    const r = 7.8;
    camera.position.set(Math.sin(yaw.current) * r, 2.6, Math.cos(yaw.current) * r);
    camera.lookAt(look);
    if (moving) invalidate();
    if (!ready.current) { ready.current = true; requestAnimationFrame(() => onReady?.()); }
  });
  return null;
}

export default function ProductScene({ view, onSlow, onReady, still, tick = 0 }: {
  view: React.MutableRefObject<View>; onSlow?: () => void; onReady?: () => void; still?: boolean; tick?: number;
}) {
  const state = useRef<State>({ ...initialState(), dust: 0, twinDim: 0.2, carriage: CARRIAGE_X, explode: view.current.explode ? 1 : 0 });
  return (
    <Canvas frameloop="demand" shadows dpr={still ? 2 : [1, 1.75]} camera={{ fov: 32, near: 0.1, far: 60, position: [3, 2.6, 5] }}
      gl={{ antialias: true, alpha: true }} aria-hidden>
      <hemisphereLight args={["#fff1dc", "#201e1b", 0.7]} />
      <directionalLight castShadow position={[4, 6, 3]} intensity={2.2} color="#fff1d6" shadow-mapSize={[1024, 1024]}
        shadow-camera-left={-4} shadow-camera-right={4} shadow-camera-top={4} shadow-camera-bottom={-4} shadow-bias={-0.0004} />
      <directionalLight position={[-5, 3, -3]} intensity={0.7} color="#e6d6bf" />
      <mesh receiveShadow rotation={[-Math.PI / 2, 0, 0]} position={[0, GROUND, 0]}>
        <circleGeometry args={[4.2, 64]} />
        <meshStandardMaterial color="#2b2824" roughness={0.9} />
      </mesh>
      <Suspense fallback={null}>
        <DockModel state={state} />
        <Rig view={view} state={state} onSlow={onSlow} onReady={onReady} tick={tick} />
      </Suspense>
    </Canvas>
  );
}
