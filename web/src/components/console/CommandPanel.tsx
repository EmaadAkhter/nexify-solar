"use client";
// Clean now / Stop. The command waits on the server until the dock's next
// upload (every 30 s or so) and the dock reports back what it did.
import { useRouter } from "next/navigation";
import { useCallback, useEffect, useState } from "react";
import { edit, myName } from "@/lib/edit";
import { ago } from "@/lib/format";
import s from "./console.module.css";

interface Cmd { id: string; kind: "clean" | "stop"; status: string; by: string | null; createdAt: number | null; doneAt: number | null; result: string | null }

const STATUS: Record<string, string> = {
  queued: "waiting for the dock", sent: "sent to the dock", done: "done", failed: "not done",
  expired: "expired, the dock did not report", cancelled: "cancelled",
};

export function CommandPanel({ deviceId }: { deviceId: string }) {
  const router = useRouter();
  const [cmds, setCmds] = useState<Cmd[]>([]);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState("");
  const load = useCallback(async () => {
    try { setCmds((await edit<{ commands: Cmd[] }>("GET", `devices/${deviceId}/commands`)).commands); } catch { /* keep the last list */ }
  }, [deviceId]);
  const pending = cmds.some((c) => c.status === "queued" || c.status === "sent");

  useEffect(() => { load(); }, [load]);
  useEffect(() => {
    if (!pending) return;
    const id = setInterval(async () => { await load(); }, 4000);
    return () => clearInterval(id);
  }, [pending, load]);
  // When a command finishes, the page's robot state and case files change too.
  const lastDone = cmds.find((c) => c.doneAt)?.doneAt ?? 0;
  useEffect(() => { if (lastDone && Date.now() - lastDone < 60000) router.refresh(); }, [lastDone, router]);

  async function send(kind: "clean" | "stop") {
    setBusy(true); setErr("");
    try { await edit("POST", `devices/${deviceId}/commands`, { kind, by: myName() || undefined }); await load(); }
    catch (x) { setErr(x instanceof Error ? x.message : "Could not send."); }
    finally { setBusy(false); }
  }
  async function cancel(id: string) {
    try { await edit("POST", `devices/${deviceId}/commands/${id}/cancel`); await load(); }
    catch (x) { setErr(x instanceof Error ? x.message : "Could not cancel."); }
  }

  return (
    <div className={s.cmdPanel}>
      <div className={s.devActions}>
        <button type="button" className={s.primaryBtn} disabled={busy} onClick={() => send("clean")}>Clean now</button>
        <button type="button" className={s.ghostBtn} disabled={busy} onClick={() => send("stop")}>Stop</button>
      </div>
      <p className={s.editHint}>The dock picks this up at its next upload, usually within 30 seconds.</p>
      {err && <p className={s.editErr} role="alert">{err}</p>}
      {cmds.length > 0 && (
        <ul className={s.cmdList} aria-live="polite">
          {cmds.slice(0, 4).map((c) => (
            <li key={c.id} data-status={c.status}>
              <span><b>{c.kind === "clean" ? "Clean now" : "Stop"}</b>, {STATUS[c.status] ?? c.status}{c.result ? `: ${c.result}` : ""}</span>
              <span className={s.rowSub}>
                {c.by ?? "Console"}, {ago(c.createdAt)}
                {c.status === "queued" && <> · <button type="button" className={s.linkBtn} onClick={() => cancel(c.id)}>Cancel</button></>}
              </span>
            </li>
          ))}
        </ul>
      )}
    </div>
  );
}
