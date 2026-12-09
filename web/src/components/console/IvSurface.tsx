"use client";
// 3D I–V history: one sweep per day laid side by side, so the curve's shape
// over two weeks becomes a surface. Dust lowers the whole front edge; a
// shadow carves a step; a bad connector bends the knee.
import { Canvas, useThree } from "@react-three/fiber";
import { useEffect, useMemo, useRef } from "react";
import * as THREE from "three";
import type { IvDay } from "@/lib/types";

const NV = 48, W = 10, D = 7, H = 3.6;

export interface Grid { rows: number[][]; vmax: number; imax: number; pmax: number }

/** Resample every sweep onto one voltage grid, current scaled to 1000 W/m². */
export function toGrid(days: IvDay[]): Grid {
  const vmax = Math.max(...days.map((d) => Math.max(...d.v, 0)), 1);
  const rows = days.map((d) => {
    const k = d.g > 50 ? 1000 / d.g : 1;
    const out: number[] = [];
    for (let n = 0; n < NV; n++) {
      const v = (n / (NV - 1)) * vmax;
      let j = d.v.findIndex((x) => x >= v);
      let cur = 0;
      if (j === 0) cur = d.i[0];
      else if (j > 0) { const t = (v - d.v[j - 1]) / (d.v[j] - d.v[j - 1] || 1); cur = d.i[j - 1] + t * (d.i[j] - d.i[j - 1]); }
      out.push(Math.max(0, cur * k));
    }
    return out;
  });
  const imax = Math.max(...rows.flat(), 0.01);
  let pmax = 0.01;
  rows.forEach((r) => r.forEach((i, n) => { pmax = Math.max(pmax, i * (n / (NV - 1)) * vmax); }));
  return { rows, vmax, imax, pmax };
}

// Sequential, one hue: low power is dim, high power is bright amber.
const LOW = new THREE.Color("#2a2410"), HIGH = new THREE.Color("#f5b83a");

function Surface({ grid, selected }: { grid: Grid; selected: number }) {
  const nT = grid.rows.length;
  const { geo, lines } = useMemo(() => {
    const pos = new Float32Array(nT * NV * 3), col = new Float32Array(nT * NV * 3), idx: number[] = [];
    const c = new THREE.Color();
    grid.rows.forEach((row, t) => row.forEach((i, n) => {
      const k = (t * NV + n) * 3;
      const x = (n / (NV - 1)) * W - W / 2;
      const z = nT > 1 ? (t / (nT - 1)) * D - D / 2 : 0;
      pos[k] = x; pos[k + 1] = (i / grid.imax) * H; pos[k + 2] = z;
      c.copy(LOW).lerp(HIGH, Math.min(1, (i * (n / (NV - 1)) * grid.vmax) / grid.pmax) ** 0.8);
      col[k] = c.r; col[k + 1] = c.g; col[k + 2] = c.b;
    }));
    for (let t = 0; t < nT - 1; t++) for (let n = 0; n < NV - 1; n++) {
      const a = t * NV + n, b = a + 1, d = a + NV, e = d + 1;
      idx.push(a, d, b, b, d, e);
    }
    const g = new THREE.BufferGeometry();
    g.setAttribute("position", new THREE.BufferAttribute(pos, 3));
    g.setAttribute("color", new THREE.BufferAttribute(col, 3));
    g.setIndex(idx);
    g.computeVertexNormals();
    const ls = grid.rows.map((_, t) => {
      const lg = new THREE.BufferGeometry();
      lg.setAttribute("position", new THREE.BufferAttribute(pos.slice(t * NV * 3, (t + 1) * NV * 3), 3));
      return lg;
    });
    return { geo: g, lines: ls };
  }, [grid, nT]);

  return (
    <group position={[0, -H / 2, 0]}>
      <mesh geometry={geo}>
        <meshStandardMaterial vertexColors side={THREE.DoubleSide} roughness={0.7} metalness={0.05} transparent opacity={0.92} />
      </mesh>
      {lines.map((lg, t) => (
        // @ts-expect-error: R3F's <line> is THREE.Line, not the SVG element
        <line key={t} geometry={lg}>
          <lineBasicMaterial color={t === selected ? "#ffffff" : "#161411"} transparent opacity={t === selected ? 1 : 0.35} linewidth={1} />
        </line>
      ))}
      {/* Floor and axes */}
      <gridHelper args={[W, 10, "#3a3630", "#2b2824"]} position={[0, 0, 0]} scale={[1, 1, D / W]} />
    </group>
  );
}

function Rig({ yaw, pitch }: { yaw: number; pitch: number }) {
  const { camera, invalidate } = useThree();
  useEffect(() => {
    const r = 15.5;
    camera.position.set(r * Math.sin(yaw) * Math.cos(pitch), r * Math.sin(pitch), r * Math.cos(yaw) * Math.cos(pitch));
    camera.lookAt(0, -0.4, 0);
    invalidate();
  }, [camera, yaw, pitch, invalidate]);
  return null;
}

export default function IvSurface({ grid, selected, yaw, pitch }: { grid: Grid; selected: number; yaw: number; pitch: number }) {
  const ready = useRef(false);
  ready.current = true;
  return (
    <Canvas frameloop="demand" dpr={[1, 2]} camera={{ fov: 34, near: 0.5, far: 100 }} gl={{ antialias: true, alpha: true }}>
      <ambientLight intensity={0.8} />
      <directionalLight position={[6, 10, 8]} intensity={1.4} />
      <Rig yaw={yaw} pitch={pitch} />
      <Surface grid={grid} selected={selected} />
    </Canvas>
  );
}
