const IST = "Asia/Kolkata";

export function time(t: number | null | undefined) {
  if (!t) return "—";
  return new Intl.DateTimeFormat("en-IN", { hour: "2-digit", minute: "2-digit", hour12: false, timeZone: IST }).format(t);
}

export function dayTime(t: number) {
  return new Intl.DateTimeFormat("en-IN", { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit", hour12: false, timeZone: IST }).format(t);
}

export function day(t: number) {
  return new Intl.DateTimeFormat("en-IN", { day: "numeric", month: "short", timeZone: IST }).format(t);
}

export function inr(n: number) {
  return "₹" + Math.round(n).toLocaleString("en-IN");
}

export function kwh(n: number) {
  if (n < 1) return `${Math.round(n * 1000)} Wh`;
  return `${n.toFixed(n < 10 ? 1 : 0)} kWh`;
}

export function power(w: number, unit: "W" | "kW") {
  return unit === "kW" ? `${(w / 1000).toFixed(2)} kW` : `${w.toFixed(1)} W`;
}

export function pct(n: number | null | undefined, dp = 0) {
  return n == null || Number.isNaN(n) ? "—" : `${n.toFixed(dp)}%`;
}

export function ago(t: number | null) {
  if (!t) return "never";
  const s = Math.round((Date.now() - t) / 1000);
  if (s < 90) return "just now";
  if (s < 3600) return `${Math.round(s / 60)} min ago`;
  if (s < 86400) return `${Math.round(s / 3600)} h ago`;
  return `${Math.round(s / 86400)} days ago`;
}
