// Should this device get the WebGL scenes? See deviceTier in lib/device.ts.
import { deviceTier } from "@/lib/device";

export const canRun3D = (): boolean => deviceTier() === "full";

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
