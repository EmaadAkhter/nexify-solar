import type { CaseFile } from "@/lib/types";
import { VERDICT } from "@/lib/verdicts";
import { dayTime, kwh } from "@/lib/format";
import s from "./console.module.css";

const OUTCOME = { open: "Open", resolved: "Confirmed and fixed", revised: "Verdict revised" };

export function CaseFiles({ cases }: { cases: CaseFile[] }) {
  if (!cases.length) return <p className={s.empty}>No cases yet. When output drops and the dock names a cause, the case opens here.</p>;
  return (
    <ol className={s.cases}>
      {cases.map((c) => (
        <li key={c.id} className={s.case} style={{ ["--vc" as string]: VERDICT[c.cause]?.color ?? "var(--v-quiet)" }}>
          <div className={s.caseHead}>
            <h3>{c.title}</h3>
            <span className={s.caseOutcome} data-outcome={c.outcome}>{OUTCOME[c.outcome]}</span>
          </div>
          <ol className={s.steps}>
            {c.steps.map((st, k) => (
              <li key={k}><time>{dayTime(st.t)}</time><span>{st.text}</span></li>
            ))}
          </ol>
          {(c.kwhRecoveredPerDay || c.waterL) && (
            <p className={s.caseFoot}>
              {c.kwhRecoveredPerDay ? `${kwh(c.kwhRecoveredPerDay)} a day recovered` : ""}
              {c.kwhRecoveredPerDay && c.waterL ? ", " : ""}
              {c.waterL ? `${c.waterL} L of water used` : ""}
            </p>
          )}
        </li>
      ))}
    </ol>
  );
}
