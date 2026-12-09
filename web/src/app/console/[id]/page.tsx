import Link from "next/link";
import { notFound, redirect } from "next/navigation";
import { atLeast, caller, currentRole, signedIn } from "@/lib/access";
import { getSite } from "@/lib/data";
import { ACTION, VERDICT } from "@/lib/verdicts";
import { ago, day, inr, kwh, pct, time } from "@/lib/format";
import { demoDay } from "@/lib/demo";
import { DayPicker } from "@/components/console/DayPicker";
import { SiteSettings } from "@/components/console/SiteSettings";
import { DeviceList } from "@/components/console/DeviceList";
import { CommandPanel } from "@/components/console/CommandPanel";

function longDay(ms: number) {
  return new Intl.DateTimeFormat("en-IN", { weekday: "short", day: "numeric", month: "short", timeZone: "Asia/Kolkata" }).format(new Date(ms + 6 * 3600000));
}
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

export default async function SitePage({ params, searchParams }: {
  params: Promise<{ id: string }>; searchParams: Promise<{ day?: string }>;
}) {
  const { id } = await params;
  const { day: dayParam } = await searchParams;
  const inside = await signedIn();
  const site = await getSite(id, { live: inside, day: dayParam, who: await caller() });
  const role = await currentRole();
  if (!site && !inside) redirect(`/console/login?next=${encodeURIComponent(`/console/${id}`)}`);
  if (!site) notFound();
  const v = VERDICT[site.verdict];
  // The day shown: chosen with the picker (Rust API), else the demo's day.
  const todayIst = new Date(Date.now() + 5.5 * 3600000).toISOString().slice(0, 10);
  const shown = site.day
    ? { start: site.day.start, label: site.day.isToday ? "Today" : longDay(site.day.start) }
    : demoDay(Date.now());
  const { start, label } = shown;
  const relative = label === "Today" || label === "Yesterday";
  const onDay = relative ? label.toLowerCase() : `on ${label}`;
  const dayLabels = Array.from({ length: 14 }, (_, k) => k - 13).map((d) => (d === 0 ? label : day(start + d * 86400000 + 6 * 3600000)));
  // Only your own org's sites are editable, by role; demo sites are read-only.
  const own = Boolean(site.day && site.own);
  const operate = own && atLeast(role, "operator");
  const editable = own && atLeast(role, "admin");
  const agreeing = site.witnesses.filter((w) => w.stance === "supports").length;

  return (
    <div style={{ ["--vc" as string]: v.color }}>
      <div className={s.crumb}>
        <Link href="/console">Fleet</Link><span aria-hidden>/</span>
        <span>{site.name}, {site.city}</span>
        <span className="tag-sim">{site.live ? `Live device, last report ${ago(site.lastSeen)}` : site.lastSeen && site.devices ? `Simulated dock, last report ${ago(site.lastSeen)}` : "Demo data (simulated)"}</span>
        {site.day && <DayPicker day={site.day} today={todayIst} />}
      </div>

      <div className={s.siteBar}>
      <nav className={s.sectionNav} aria-label="On this page">
        <a href="#verdict">Verdict</a>
        <a href="#energy">Energy</a>
        <a href="#fingerprint">Fingerprint</a>
        {site.ivHistory && site.ivHistory.length > 1 && <a href="#history">I–V history</a>}
        <a href="#cases">Cases and robot</a>
        {editable && site.devices && <a href="#devices">Devices</a>}
        {site.attachments && site.attachments.length > 0 && <a href="#hardware">Hardware</a>}
      </nav>
      {editable && (
        <div className={s.siteTools}>
          <SiteSettings id={site.id} name={site.name} city={site.city} systemKw={site.systemKw} tariff={site.tariff} lat={site.lat} lon={site.lon} />
        </div>
      )}
      </div>

      <section className={s.top} id="verdict" aria-label="Verdict">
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
            <div className={s.fact}><span className={s.factValue}>{kwh(site.kwhToday)}</span><span className={s.factLabel}>made {onDay}</span></div>
          </div>
        </div>
        <div className={s.board}>
          <h2 className={s.boardHead}>What the four layers say</h2>
          <Evidence witnesses={site.witnesses} />
          <p className={s.ruleNote}>
            {agreeing} of 4 layers agree. The panel is only blamed when two independent sunlight sources say the light was normal.
          </p>
        </div>
      </section>

      <section className={s.panel} id="energy">
        <div className={s.panelHead}>
          <h2>{relative ? `Where ${label.toLowerCase()}’s energy went` : `Where the energy went on ${label}`}</h2>
          <p>Bottom band: what the panels made. Above it, what they should have made but didn&apos;t, by cause. Top: what a clear sky would have added.</p>
        </div>
        <LossRiver data={site.river} totals={site.riverTotalsKwh} unit={site.unit} tariff={site.tariff} />
      </section>

      <section className={`${s.panel} ${s.grid2}`} id="fingerprint">
        <div>
          <div className={s.panelHead}><h2>I–V fingerprint</h2></div>
          <IvFingerprint sweep={site.sweep} baseline={site.baseline} />
        </div>
        <div>
          <div className={s.panelHead}><h2>Sun clock, 14 days to {label === "Today" ? "today" : label}</h2></div>
          <SunClock cells={site.sunClock} dayLabels={dayLabels} />
        </div>
      </section>

      {site.ivHistory && site.ivHistory.length > 1 && (
        <section className={s.panel} id="history">
          <div className={s.panelHead}>
            <h2>I–V history, {site.ivHistory.length} days to {label === "Today" ? "today" : label}</h2>
            <p>One sweep a day, side by side. Dust lowers the whole edge, a shadow cuts a step, a bad connector softens the knee. Drag to turn it.</p>
          </div>
          <IvHistory days={site.ivHistory} />
        </section>
      )}

      <section className={`${s.panel} ${s.grid75}`} id="cases">
        <div>
          <div className={s.panelHead}><h2>Case files</h2><p>Every diagnosis, what was done, and whether it worked.</p></div>
          <CaseFiles cases={site.cases} siteId={site.id} editable={operate} />
        </div>
        <div>
          <div className={s.panelHead}><h2>Cleaning robot</h2></div>
          <RobotRail state={site.robot} progress={site.robotProgress} nextCleanAt={site.nextCleanAt} />
          {operate && site.deviceId && <CommandPanel deviceId={site.deviceId} />}
        </div>
      </section>

      {editable && site.devices && (
        <section className={s.panel} id="devices">
          <div className={s.panelHead}><h2>Devices</h2><p>Rename a device, or take it off this site.</p></div>
          <DeviceList devices={site.devices} />
        </section>
      )}

      {site.attachments && site.attachments.length > 0 && (
        <section className={s.panel} id="hardware">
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
