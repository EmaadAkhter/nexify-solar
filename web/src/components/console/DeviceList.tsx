"use client";
// The site's devices: rename one, or remove it from the site (it can be
// claimed again later with a fresh code).
import { useRouter } from "next/navigation";
import { useState } from "react";
import { edit } from "@/lib/edit";
import s from "./console.module.css";

type Device = { device_id: string; kind: string | null; name: string | null };

function Row({ d }: { d: Device }) {
  const router = useRouter();
  const [mode, setMode] = useState<"view" | "rename" | "remove">("view");
  const [name, setName] = useState(d.name ?? "");
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState("");
  const run = async (fn: () => Promise<unknown>) => {
    setBusy(true); setErr("");
    try { await fn(); setMode("view"); router.refresh(); } catch (x) { setErr(x instanceof Error ? x.message : "Failed."); } finally { setBusy(false); }
  };
  return (
    <li className={s.devRow}>
      <div>
        {mode === "rename" ? (
          <form onSubmit={(e) => { e.preventDefault(); run(() => edit("PATCH", `devices/${d.device_id}`, { name })); }} className={s.inlineForm}>
            <label className="sr-only" htmlFor={`n-${d.device_id}`}>Device name</label>
            <input id={`n-${d.device_id}`} value={name} onChange={(e) => setName(e.target.value)} maxLength={60} required autoFocus />
            <button className={s.primaryBtn} disabled={busy}>Save</button>
            <button type="button" className={s.ghostBtn} onClick={() => setMode("view")}>Cancel</button>
          </form>
        ) : (
          <>
            <span className={s.devName}>{d.name || "Unnamed device"}</span>
            <span className={s.rowSub}> {d.kind ?? "device"} · <code>{d.device_id}</code></span>
          </>
        )}
        {err && <p className={s.editErr} role="alert">{err}</p>}
      </div>
      {mode === "view" && (
        <div className={s.devActions}>
          <button type="button" className={s.ghostBtn} onClick={() => setMode("rename")}>Rename</button>
          <button type="button" className={s.ghostBtn} onClick={() => setMode("remove")}>Remove</button>
        </div>
      )}
      {mode === "remove" && (
        <div className={s.devActions}>
          <span className={s.rowSub}>Take it off this site? Its data stays.</span>
          <button type="button" className={s.dangerBtn} disabled={busy} onClick={() => run(() => edit("DELETE", `devices/${d.device_id}`))}>Remove</button>
          <button type="button" className={s.ghostBtn} onClick={() => setMode("view")}>Keep</button>
        </div>
      )}
    </li>
  );
}

export function DeviceList({ devices }: { devices: Device[] }) {
  if (!devices.length) return <p className={s.empty}>No devices on this site. Add one with a claim code.</p>;
  return <ul className={s.devList}>{devices.map((d) => <Row key={d.device_id} d={d} />)}</ul>;
}
