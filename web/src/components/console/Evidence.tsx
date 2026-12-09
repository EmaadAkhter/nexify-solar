// The evidence board: the four reference layers as four witnesses. The
// two-source rule is visible: a verdict needs witnesses that agree.
import type { Witness } from "@/lib/types";
import s from "./console.module.css";

const STANCE: Record<Witness["stance"], { mark: string; word: string }> = {
  supports: { mark: "✓", word: "Agrees" },
  disagrees: { mark: "✕", word: "Disagrees" },
  neutral: { mark: "–", word: "No view" },
  offline: { mark: "○", word: "Offline" },
};

export function Evidence({ witnesses }: { witnesses: Witness[] }) {
  return (
    <ul className={s.witnesses}>
      {witnesses.map((w) => (
        <li key={w.layer} className={`cell ${s.witness}`} data-stance={w.stance}>
          <div className={s.wHead}>
            <span className={s.wName}>{w.name}</span>
            <span className={s.wStance} title={STANCE[w.stance].word}>
              <span aria-hidden>{STANCE[w.stance].mark}</span> {STANCE[w.stance].word}
            </span>
          </div>
          <div className={s.wValue}>{w.value}</div>
          <p className={s.wSays}>{w.says}</p>
        </li>
      ))}
    </ul>
  );
}
