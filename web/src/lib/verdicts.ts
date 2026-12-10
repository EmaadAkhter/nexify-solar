import type { Action, RobotState, Verdict } from "./types";

/** How each verdict reads to a person. Colours are CSS custom properties from globals.css. */
export const VERDICT: Record<Verdict, { title: string; short: string; color: string }> = {
  healthy:   { title: "All good",            short: "Healthy",      color: "var(--v-healthy)" },
  low_light: { title: "Resting",             short: "Too dark",     color: "var(--v-quiet)" },
  cloud:     { title: "Cloudy, not faulty",  short: "Cloud",        color: "var(--c-cloud)" },
  dust:      { title: "Dusty panels",        short: "Dust",         color: "var(--c-dust)" },
  shade:     { title: "A new shadow",        short: "Shade",        color: "var(--c-shade)" },
  wiring:    { title: "Wiring fault",        short: "Wiring",       color: "var(--c-wiring)" },
  ref_fault: { title: "A sensor needs a wipe", short: "Sensor",     color: "var(--v-ref)" },
  uncertain: { title: "Not sure yet",        short: "Uncertain",    color: "var(--v-quiet)" },
  watching:  { title: "Watching a dip",      short: "Watching",     color: "var(--v-quiet)" },
  starting:  { title: "Starting up",         short: "Starting",     color: "var(--v-quiet)" },
};

export const ACTION: Record<Action, string> = {
  none: "Nothing to do",
  clean_scheduled: "Clean at the next dusk window",
  cleaning: "Robot is cleaning now",
  check_shade: "Look for something new shading the panels",
  call_installer: "Send a technician to check connectors",
  clean_ref_cell: "Wipe the reference cell",
  verifying: "Checking that the clean brought output back",
};

export const ROBOT: Record<RobotState, string> = {
  docked: "Parked at the dock",
  homing: "Returning to the dock",
  dry_out: "Dry brushing, outbound",
  dry_back: "Dry brushing, return",
  checking: "Checking for dust that stuck",
  mist_out: "Misting and brushing",
  mist_back: "Brushing after spray",
  fault: "Stopped, needs a check",
  aborting: "Stopping, going home",
};

/** Verdicts that are the panel's fault and cost money. */
export const FAULTS: Verdict[] = ["dust", "shade", "wiring"];

export function needsAttention(v: Verdict) {
  return v === "dust" || v === "shade" || v === "wiring" || v === "ref_fault";
}
