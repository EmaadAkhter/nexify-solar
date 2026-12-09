"use client";
// Charts draw in a fixed viewBox and scale to their box. On a phone that shrinks
// 12 px labels to 7 px. useFit measures the drawn width so a chart can keep its
// text at real size: `k` is how much the viewBox is shrunk (1 on desktop), and
// `--k` on the svg lets CSS scale label sizes back up.
import { useLayoutEffect, useState, type RefObject } from "react";

export function useFit(ref: RefObject<Element | null>, viewW: number, maxK = 1.8) {
  const [w, setW] = useState(0);
  useLayoutEffect(() => {
    const el = ref.current;
    if (!el) return;
    const ro = new ResizeObserver(([e]) => setW(Math.round(e.contentRect.width)));
    ro.observe(el);
    return () => ro.disconnect();
  }, [ref]);
  const k = w > 0 ? Math.min(maxK, Math.max(1, viewW / w)) : 1;
  // No style at all at k = 1: the CSP blocks style attributes in server HTML.
  return { width: w, k, style: k > 1 ? ({ "--k": k.toFixed(3) } as React.CSSProperties) : undefined };
}
