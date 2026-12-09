// One answer, per visit, to "how much motion can this device afford?"
//   full:  large screen with a mouse or trackpad, WebGL2, 4+ cores, 4+ GB, a decent
//          connection. Gets the 3D scenes.
//   light: everything else. Gets stills where there is 3D; every 2D/CSS animation
//          still plays, so a cheap phone never sees a dead page.
//   still: the person asked for reduced motion. Final frames, nothing moves.
// The tier only chooses how rich an animation is. It is never a reason to stop a
// 2D animation on a capable machine.
export type Tier = "full" | "light" | "still";

type Nav = Navigator & {
  deviceMemory?: number;
  connection?: { saveData?: boolean; effectiveType?: string };
};

let cached: Tier | null = null;

export function deviceTier(): Tier {
  if (typeof window === "undefined") return "light";
  if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return "still";
  if (cached) return cached;
  cached = probe();
  return cached;
}

function probe(): Tier {
  // Phones and small tablets: the 3D sits below the copy there, and a mid-range
  // phone pays for it in input delay.
  if (!window.matchMedia("(min-width: 1024px) and (pointer: fine)").matches) return "light";
  const n = navigator as Nav;
  if ((n.hardwareConcurrency ?? 0) < 4) return "light";
  if (n.deviceMemory !== undefined && n.deviceMemory < 4) return "light";
  if (n.connection?.saveData) return "light";
  if (n.connection?.effectiveType && /(^|-)2g|3g/.test(n.connection.effectiveType)) return "light";
  try {
    const c = document.createElement("canvas");
    const gl = c.getContext("webgl2");
    if (!gl) return "light";
    gl.getExtension("WEBGL_lose_context")?.loseContext();
  } catch { return "light"; }
  return "full";
}
