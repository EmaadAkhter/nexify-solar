"use client";
import dynamic from "next/dynamic";
import { useRef } from "react";
import type { View } from "@/components/site/three/ProductScene";

const HeroScene = dynamic(() => import("@/components/site/three/HeroScene"), { ssr: false });
const ProductScene = dynamic(() => import("@/components/site/three/ProductScene"), { ssr: false });
const RoofScene = dynamic(() => import("@/components/site/roof/RoofScene"), { ssr: false });

export function RenderClient({ v, p, explode }: { v: string; p: number; explode: boolean }) {
  const view = useRef<View>({ yaw: 0.7, explode });
  const progress = useRef(p);
  const inv = useRef<(() => void) | null>(null);
  return (
    <div id="stage" className={`render-stage render-${v}`}>
      {v === "hero" && <HeroScene still={p} />}
      {v === "product" && <ProductScene view={view} still />}
      {v === "roof" && <RoofScene progress={progress} invalidateRef={inv} />}
    </div>
  );
}
