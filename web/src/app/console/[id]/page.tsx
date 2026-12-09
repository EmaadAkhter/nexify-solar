import Link from "next/link";
import { notFound, redirect } from "next/navigation";
import { signedIn } from "@/lib/access";
import { getSite } from "@/lib/data";
import { ACTION, VERDICT } from "@/lib/verdicts";
import { ago, day, inr, kwh, pct, time } from "@/lib/format";
import { demoDay } from "@/lib/demo";
import { Evidence } from "@/components/console/Evidence";
import { LossRiver } from "@/components/console/LossRiver";
import { IvFingerprint } from "@/components/console/IvFingerprint";
import { SunClock } from "@/components/console/SunClock";
import { CaseFiles } from "@/components/console/CaseFiles";
import { RobotRail } from "@/components/console/RobotRail";
import { Hardware } from "@/components/console/Hardware";
import { IvHistory } from "@/components/console/IvHistory";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";

export default async function SitePage({ params }: { params: Promise<{ id: string }> }) {
  const { id } = await params;
  const inside = await signedIn();
  const site = await getSite(id, { live: inside });
  if (!site && !inside) redirect(`/console/login?next=${encodeURIComponent(`/console/${id}`)}`);
  if (!site) notFound();
  const v = VERDICT[site.verdict];
  const { start, label } = demoDay(Date.now());
  const dayLabels = Array.from({ length: 14 }, (_, k) => k - 13).map((d) => (d === 0 ? label : day(start + d * 86400000 + 6 * 3600000)));
  const agreeing = site.witnesses.filter((w) => w.stance === "supports").length;

  return (
    <div style={{ ["--vc" as string]: v.color }}>
      <div className={s.crumb}>
        <Link href="/console">Fleet</Link><span aria-hidden>/</span>
        <span>{site.name}, {site.city}</span>
        <span className="tag-sim">{site.live ? `Live device, last report ${ago(site.lastSeen)}` : site.lastSeen && site.devices ? `Simulated dock, last report ${ago(site.lastSeen)}` : "Demo data (simulated)"}</span>
      </div>

      <section className={s.top}>
        <div className={s.verdict}>
          <h1 className={s.verdictTitle}>{v.title}</h1>
          <p className={s.verdictReason}>{site.reason}</p>
          <p className={s.verdictAction}>
            {site.action === "clean_scheduled" && site.nextCleanAt ? `Robot cleans at ${time(site.nextCleanAt)}, in the dusk window` : ACTION[site.action]}
          </p>
          <div className={s.facts}>
            <div className={s.fact}><span className={s.factValue}>{pct(site.lossPct, 1)}</span><span className={s.factLabel}>below expected</span></div>
            <div className={s.fact}><span className={s.factValue}>{site.inrLostPerDay >= 1 ? inr(site.inrLostPerDay) : "₹0"}</span><span className={s.factLabel}>a day, if left</span></div>
            <div className={s.fact}><span className={s.factValue}>{site.confidence}%</span><span className={s.factLabel}>sure</span></div>
            <div className={s.fact}><span className={s.factValue}>{kwh(site.kwhToday)}</span><span className={s.factLabel}>made {label.toLowerCase()}</span></div>
          </div>
        </div>
        <div>
          <Evidence witnesses={site.witnesses} />
          <p className={s.ruleNote}>
            {agreeing} of 4 layers agree. The panel is only blamed when two independent sunlight sources say the light was normal.
          </p>
        </div>
      </section>

      <section className={s.panel}>
        <div className={s.panelHead}>
          <h2>Where {label.toLowerCase()}&apos;s energy went</h2>
          <p>Bottom band: what the panels made. Above it, what they should have made but didn&apos;t, by cause. Top: what a clear sky would have added.</p>
        </div>
        <LossRiver data={site.river} totals={site.riverTotalsKwh} unit={site.unit} tariff={site.tariff} />
      </section>

      <section className={`${s.panel} ${s.grid2}`}>
        <div>
          <div className={s.panelHead}><h2>I–V fingerprint</h2></div>
          <IvFingerprint sweep={site.sweep} baseline={site.baseline} />
        </div>
        <div>
          <div className={s.panelHead}><h2>Sun clock, last 14 days</h2></div>
          <SunClock cells={site.sunClock} dayLabels={dayLabels} />
        </div>
      </section>

      {site.ivHistory && site.ivHistory.length > 1 && (
        <section className={s.panel}>
          <div className={s.panelHead}>
            <h2>I–V history, last {site.ivHistory.length} days</h2>
            <p>One sweep a day, side by side. Dust lowers the whole edge, a shadow cuts a step, a bad connector softens the knee. Drag to turn it.</p>
          </div>
          <IvHistory days={site.ivHistory} />
        </section>
      )}

      <section className={`${s.panel} ${s.grid75}`}>
        <div>
          <div className={s.panelHead}><h2>Case files</h2><p>Every diagnosis, what was done, and whether it worked.</p></div>
          <CaseFiles cases={site.cases} />
        </div>
        <div>
          <div className={s.panelHead}><h2>Cleaning robot</h2></div>
          <RobotRail state={site.robot} progress={site.robotProgress} nextCleanAt={site.nextCleanAt} />
        </div>
      </section>

      {site.attachments && site.attachments.length > 0 && (
        <section className={s.panel}>
          <div className={s.panelHead}>
            <h2>Hardware</h2>
            <p>What {site.deviceId ?? "the dock"} reports is connected to it.</p>
          </div>
          <Hardware attachments={site.attachments} boxCheck={site.boxCheck} />
        </section>
      )}
    </div>
  );
}
