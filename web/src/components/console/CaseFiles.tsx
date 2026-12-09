"use client";
import { useRouter } from "next/navigation";
import { useState } from "react";
import type { CaseFile } from "@/lib/types";
import { VERDICT } from "@/lib/verdicts";
import { dayTime, kwh } from "@/lib/format";
import { edit, myName, setMyName } from "@/lib/edit";
import s from "./console.module.css";

const OUTCOME = { open: "Open", resolved: "Confirmed and fixed", revised: "Verdict revised" };

function CaseActions({ siteId, c }: { siteId: string; c: CaseFile }) {
  const router = useRouter();
  const [writing, setWriting] = useState(false);
  const [text, setText] = useState("");
  const [by, setBy] = useState(() => myName());
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState("");
  const run = async (fn: () => Promise<unknown>) => {
    setBusy(true); setErr("");
    try { await fn(); router.refresh(); return true; } catch (x) { setErr(x instanceof Error ? x.message : "Failed."); return false; } finally { setBusy(false); }
  };
  return (
    <div className={s.caseActions}>
      {!writing && (
        <div className={s.devActions}>
          {c.outcome === "open" && !c.acked && (
            <button type="button" className={s.ghostBtn} disabled={busy}
              onClick={() => run(() => edit("POST", `sites/${siteId}/cases/${c.id}/ack`, { by: by || undefined }))}>Acknowledge</button>
          )}
          <button type="button" className={s.ghostBtn} onClick={() => setWriting(true)}>Add a note</button>
        </div>
      )}
      {writing && (
        <form className={s.noteForm} onSubmit={async (e) => {
          e.preventDefault();
          if (by) setMyName(by);
          if (await run(() => edit("POST", `sites/${siteId}/cases/${c.id}/notes`, { text, by: by || undefined }))) { setText(""); setWriting(false); }
        }}>
          <label className="sr-only" htmlFor={`note-${c.id}`}>Note</label>
          <textarea id={`note-${c.id}`} value={text} onChange={(e) => setText(e.target.value)} maxLength={1000} required rows={2}
            placeholder="What was done, who was called, what to check next…" autoFocus />
          <div className={s.inlineForm}>
            <label className="sr-only" htmlFor={`by-${c.id}`}>Your name</label>
            <input id={`by-${c.id}`} value={by} onChange={(e) => setBy(e.target.value)} placeholder="Your name" maxLength={40} />
            <button className={s.primaryBtn} disabled={busy}>{busy ? "Saving…" : "Save note"}</button>
            <button type="button" className={s.ghostBtn} onClick={() => setWriting(false)}>Cancel</button>
          </div>
        </form>
      )}
      {err && <p className={s.editErr} role="alert">{err}</p>}
    </div>
  );
}

export function CaseFiles({ cases, siteId, editable = false }: { cases: CaseFile[]; siteId?: string; editable?: boolean }) {
  if (!cases.length) return <p className={s.empty}>No cases yet. When output drops and the dock names a cause, the case opens here.</p>;
  return (
    <ol className={s.cases}>
      {cases.map((c) => (
        <li key={c.id} className={s.case} style={{ ["--vc" as string]: VERDICT[c.cause]?.color ?? "var(--v-quiet)" }}>
          <div className={s.caseHead}>
            <h3>{c.title.charAt(0).toUpperCase() + c.title.slice(1)}</h3>
            <span className={s.caseOutcome} data-outcome={c.outcome}>
              {OUTCOME[c.outcome]}{c.outcome === "open" && c.acked ? `, seen by ${c.acked.by}` : ""}
            </span>
          </div>
          <ol className={s.steps}>
            {c.steps.map((st, k) => (
              <li key={k}><time>{dayTime(st.t)}</time><span>{st.text}</span></li>
            ))}
            {(c.notes ?? []).map((n, k) => (
              <li key={`n${k}`} className={s.note}><time>{dayTime(n.t)}</time><span><b>{n.by}:</b> {n.text}</span></li>
            ))}
          </ol>
          {(c.kwhRecoveredPerDay || c.waterL) && (
            <p className={s.caseFoot}>
              {c.kwhRecoveredPerDay ? `${kwh(c.kwhRecoveredPerDay)} a day recovered` : ""}
              {c.kwhRecoveredPerDay && c.waterL ? ", " : ""}
              {c.waterL ? `${c.waterL} L of water used` : ""}
            </p>
          )}
          {editable && siteId && <CaseActions siteId={siteId} c={c} />}
        </li>
      ))}
    </ol>
  );
}
