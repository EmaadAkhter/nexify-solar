// Should this device get the WebGL scenes? Only when it can clearly afford
// them: a large screen with a mouse or trackpad, WebGL2, 4+ cores, 4+ GB
// memory, no Save-Data, no slow connection, and no request for reduced motion. Everything else keeps the poster.
type Nav = Navigator & {
  deviceMemory?: number;
  connection?: { saveData?: boolean; effectiveType?: string };
};

export function canRun3D(): boolean {
  if (typeof window === "undefined") return false;
  if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return false;
  // Phones and small tablets get the still: the scene sits below the copy there,
  // and a mid-range phone pays for it in input delay.
  if (!window.matchMedia("(min-width: 1024px) and (pointer: fine)").matches) return false;
  const n = navigator as Nav;
  if ((n.hardwareConcurrency ?? 0) < 4) return false;
  if (n.deviceMemory !== undefined && n.deviceMemory < 4) return false;
  if (n.connection?.saveData) return false;
  if (n.connection?.effectiveType && /(^|-)2g|3g/.test(n.connection.effectiveType)) return false;
  try {
    const c = document.createElement("canvas");
    const gl = c.getContext("webgl2");
    if (!gl) return false;
    gl.getExtension("WEBGL_lose_context")?.loseContext();
  } catch { return false; }
  return true;
}

/** Run fn when the main thread is idle (or after a short delay where idle callbacks are missing). */
export function onIdle(fn: () => void): () => void {
  const w = window as Window & { requestIdleCallback?: (cb: () => void, o?: { timeout: number }) => number; cancelIdleCallback?: (id: number) => void };
  if (w.requestIdleCallback) {
    const id = w.requestIdleCallback(fn, { timeout: 2500 });
    return () => w.cancelIdleCallback?.(id);
  }
  const id = window.setTimeout(fn, 1200);
  return () => window.clearTimeout(id);
}
