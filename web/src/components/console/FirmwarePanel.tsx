"use client";
// Firmware page: the uploaded builds, each dock's version, and the Update
// button. A rollout waits on the server until the dock's next upload.
import { useCallback, useEffect, useMemo, useState } from "react";
import { edit, myName } from "@/lib/edit";
import { ago } from "@/lib/format";
import s from "./console.module.css";

export interface Release { kind: string; version: string; size: number; sha256: string; notes: string | null; uploadedBy: string | null; createdAt: number }
export interface Rollout { deviceId: string; version: string; from: string | null; status: string; detail: string | null; by: string | null; attempts: number; createdAt: number; updatedAt: number }
export interface FwDevice { id: string; kind: string | null; name: string | null; siteId: string | null; fw: string | null; simulated: boolean; lastSeen: number | null }
export interface FirmwareData { releases: Release[]; rollouts: Rollout[]; devices: FwDevice[] }

const STATUS: Record<string, string> = {
  pending: "waiting for the dock's next upload",
  downloading: "downloading",
  installed: "installed, restarting on it",
  done: "updated",
  failed: "failed",
  rolled_back: "went back to the old build",
  cancelled: "cancelled",
};
const ACTIVE = new Set(["pending", "downloading", "installed"]);

function cmp(a: string, b: string) {
  const split = (v: string) => { const [c, suf] = v.split("-", 2); return { n: c.split(".").map((x) => Number(x) || 0), suf }; };
  const x = split(a), y = split(b);
  for (let i = 0; i < 3; i++) if ((x.n[i] ?? 0) !== (y.n[i] ?? 0)) return (x.n[i] ?? 0) - (y.n[i] ?? 0);
  if (x.suf === y.suf) return 0;
  if (!x.suf) return 1;
  if (!y.suf) return -1;
  return x.suf < y.suf ? -1 : 1;
}
const mb = (n: number) => `${(n / 1048576).toFixed(2)} MB`;

export function FirmwarePanel({ initial, admin }: { initial: FirmwareData; admin: boolean }) {
  const [data, setData] = useState(initial);
  const [busy, setBusy] = useState<string | null>(null);
  const [err, setErr] = useState("");
  const releases = useMemo(() => data.releases.filter((r) => r.kind === "dock").sort((a, b) => cmp(b.version, a.version)), [data.releases]);
  const latest = releases[0]?.version;
  const [pick, setPick] = useState<Record<string, string>>({});
  const real = data.devices.filter((d) => !d.simulated && (d.kind ?? "dock") === "dock");
  const sims = data.devices.length - real.length;
  const rollout = (id: string) => data.rollouts.find((r) => r.deviceId === id);
  const inFlight = data.rollouts.some((r) => ACTIVE.has(r.status));

  const load = useCallback(async () => {
    try { setData(await edit<FirmwareData>("GET", "firmware")); } catch { /* keep the last list */ }
  }, []);
  useEffect(() => {
    if (!inFlight) return;
    const id = setInterval(load, 5000);
    return () => clearInterval(id);
  }, [inFlight, load]);

  async function update(id: string, version: string) {
    setBusy(id); setErr("");
    try { await edit("POST", `devices/${id}/firmware`, { version, by: myName() || undefined }); await load(); }
    catch (x) { setErr(x instanceof Error ? x.message : "Could not start the update."); }
    finally { setBusy(null); }
  }
  async function cancel(id: string) {
    setBusy(id); setErr("");
    try { await edit("DELETE", `devices/${id}/firmware`); await load(); }
    catch (x) { setErr(x instanceof Error ? x.message : "Could not cancel."); }
    finally { setBusy(null); }
  }
  async function updateAll() {
    if (!latest) return;
    setBusy("all"); setErr("");
    const behind = real.filter((d) => d.fw !== latest && !(rollout(d.id) && ACTIVE.has(rollout(d.id)!.status)));
    const failed: string[] = [];
    for (const d of behind) {
      try { await edit("POST", `devices/${d.id}/firmware`, { version: latest, by: myName() || undefined }); }
      catch (x) { failed.push(`${d.name ?? d.id}: ${x instanceof Error ? x.message : "failed"}`); }
    }
    await load();
    if (failed.length) setErr(failed.join(" "));
    setBusy(null);
  }
  const behindCount = latest ? real.filter((d) => d.fw !== latest && !ACTIVE.has(rollout(d.id)?.status ?? "")).length : 0;

  return (
    <div className={s.fwGrid}>
      <section className={s.teamSection} aria-labelledby="fw-docks-h">
        <div className={s.fwHead}>
          <h2 id="fw-docks-h">Docks</h2>
          {admin && latest && behindCount > 0 && (
            <button type="button" className={s.primaryBtn} disabled={busy !== null} onClick={updateAll}>
              {busy === "all" ? "Starting…" : `Update ${behindCount === 1 ? "1 dock" : `all ${behindCount} docks`} to ${latest}`}
            </button>
          )}
        </div>
        {real.length === 0 ? (
          <p className={s.editHint}>No real docks in this organisation yet.{sims > 0 ? ` The ${sims} simulated docks have no firmware to update.` : ""} Add one from Add device.</p>
        ) : (
          <ul className={s.memberList}>
            {real.map((d) => {
              const r = rollout(d.id);
              const active = r && ACTIVE.has(r.status);
              const target = pick[d.id] ?? latest ?? "";
              return (
                <li key={d.id} className={s.memberRow}>
                  <div className={s.memberWho}>
                    <b>{d.name ?? d.id}</b>
                    <span>
                      Running {d.fw ?? "unknown"}{d.lastSeen ? `, seen ${ago(d.lastSeen * 1000)}` : ", not seen yet"}
                      {latest && d.fw === latest ? " (latest)" : ""}
                    </span>
                    {r && r.status !== "cancelled" && (
                      <span className={s.fwStatus} data-status={r.status} aria-live="polite">
                        {r.version}: {STATUS[r.status] ?? r.status}
                        {r.detail && r.status !== "done" ? `. ${r.detail}` : ""}
                        {r.attempts > 0 && active ? ` (attempt ${r.attempts + 1} of 3)` : ""}
                      </span>
                    )}
                  </div>
                  {admin && (
                    <div className={s.memberActions}>
                      {active ? (
                        r!.status !== "installed" && (
                          <button type="button" className={s.ghostBtn} disabled={busy !== null} onClick={() => cancel(d.id)}>Cancel update</button>
                        )
                      ) : releases.length > 0 && (
                        <>
                          <label className={s.srOnly} htmlFor={`fw-${d.id}`}>Version for {d.name ?? d.id}</label>
                          <select id={`fw-${d.id}`} className={s.fwSelect} value={target} onChange={(e) => setPick({ ...pick, [d.id]: e.target.value })}>
                            {releases.map((rel) => <option key={rel.version} value={rel.version}>{rel.version}</option>)}
                          </select>
                          <button type="button" className={s.primaryBtn} disabled={busy !== null || !target || target === d.fw} onClick={() => update(d.id, target)}>
                            {busy === d.id ? "Starting…" : `Update to ${target}`}
                          </button>
                        </>
                      )}
                    </div>
                  )}
                </li>
              );
            })}
          </ul>
        )}
        {err && <p className={s.editErr} role="alert">{err}</p>}
        {!admin && <p className={s.editHint}>Only admins and owners can start an update.</p>}
      </section>

      <section className={s.teamSection} aria-labelledby="fw-builds-h">
        <h2 id="fw-builds-h">Builds</h2>
        {releases.length === 0 ? (
          <p className={s.editHint}>
            No builds uploaded yet. Build the dock firmware with <code>pio run</code>, then upload it with{" "}
            <code>backend/scripts/release_fw.py</code> (it needs the backend&apos;s provisioning token).
          </p>
        ) : (
          <ul className={s.cmdList}>
            {releases.map((r) => (
              <li key={r.version} data-status={r.version === latest ? "done" : undefined}>
                <span><b>{r.version}</b>{r.version === latest ? " (latest)" : ""}, {mb(r.size)}, uploaded {ago(r.createdAt * 1000)}{r.uploadedBy ? ` by ${r.uploadedBy}` : ""}</span>
                {r.notes && <span>{r.notes}</span>}
                <span className={s.fwSha} title="SHA-256 of the image">sha256 {r.sha256.slice(0, 16)}…</span>
              </li>
            ))}
          </ul>
        )}
      </section>
    </div>
  );
}
