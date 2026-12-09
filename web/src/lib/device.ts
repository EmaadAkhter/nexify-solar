// One answer, per visit, to "how much motion can this device afford?"
//   full:  large screen with a mouse or trackpad, WebGL2, 4+ cores, 4+ GB, no data
//          saver. Gets the 3D scenes.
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
  if (cached) return cached;
  // ?3d=on or ?3d=off overrides the check, for testing on a given machine.
  const force = new URLSearchParams(location.search).get("3d");
  const [tier, why] = force === "on" ? ["full", "forced on"] as const : force === "off" ? ["light", "forced off"] as const : probe();
  cached = tier;
  if (tier !== "full") console.info(`[nexify] 3D scenes off: ${why}. Add ?3d=on to the address to force them on.`);
  return cached;
}

function probe(): readonly [Tier, string] {
  if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return ["still", "the system asks for reduced motion"];
  // Phones and small tablets: the 3D sits below the copy there, and a mid-range
  // phone pays for it in input delay.
  if (!window.matchMedia("(min-width: 1024px) and (pointer: fine)").matches) return ["light", "small screen or touch-only"];
  const n = navigator as Nav;
  if ((n.hardwareConcurrency ?? 0) < 4) return ["light", "fewer than 4 CPU cores"];
  if (n.deviceMemory !== undefined && n.deviceMemory < 4) return ["light", "under 4 GB of memory"];
  // Only an explicit data-saver request counts. The browser's connection type is a
  // guess from recent round trips, so a laptop far from the server can read as
  // "3g" and lose the scene on a good connection (the model is under 2 MB anyway).
  if (n.connection?.saveData) return ["light", "data saver is on"];
  try {
    const c = document.createElement("canvas");
    const gl = c.getContext("webgl2");
    if (!gl) return ["light", "no WebGL2"];
    gl.getExtension("WEBGL_lose_context")?.loseContext();
  } catch { return ["light", "WebGL2 failed to start"]; }
  return ["full", ""];
}
