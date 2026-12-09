"use client";
// Alerts page: who hears about a site that needs a person, on which channel,
// a Test button, and the recent delivery log.
import { useState } from "react";
import { edit, myName } from "@/lib/edit";
import { ago } from "@/lib/format";
import s from "./console.module.css";

export interface AlertSettings {
  emailOn: boolean; emailMembers: boolean; emails: string[];
  smsOn: boolean; whatsappOn: boolean; phones: string[];
  includeSimulated: boolean; updatedBy: string | null; updatedAt: string | null;
}
export interface AlertLog { alertId: string; channel: string; recipient: string; siteId: string | null; title: string; status: string; detail: string | null; at: string }
export interface AlertsData {
  settings: AlertSettings;
  channels: { email: boolean; sms: boolean; whatsapp: boolean };
  log: AlertLog[];
  canEdit: boolean;
}
interface Delivery { channel: string; recipient: string; status: string; detail: string | null }

const CHANNEL: Record<string, string> = { email: "Email", sms: "SMS", whatsapp: "WhatsApp" };
const lines = (v: string) => v.split(/[\n,;]/).map((x) => x.trim()).filter(Boolean);

export function AlertsPanel({ initial }: { initial: AlertsData }) {
  const [data, setData] = useState(initial);
  const st = data.settings;
  const [f, setF] = useState({
    emailOn: st.emailOn, emailMembers: st.emailMembers, emails: st.emails.join("\n"),
    smsOn: st.smsOn, whatsappOn: st.whatsappOn, phones: st.phones.join("\n"), includeSimulated: st.includeSimulated,
  });
  const [busy, setBusy] = useState<"save" | "test" | null>(null);
  const [err, setErr] = useState("");
  const [ok, setOk] = useState("");
  const [tested, setTested] = useState<Delivery[] | null>(null);
  const can = data.canEdit;
  const off = (ch: keyof AlertsData["channels"]) => !data.channels[ch];
  const toggle = (k: "emailOn" | "emailMembers" | "smsOn" | "whatsappOn" | "includeSimulated") =>
    (e: React.ChangeEvent<HTMLInputElement>) => { setF({ ...f, [k]: e.target.checked }); setOk(""); };

  async function reload() {
    try { setData(await edit<AlertsData>("GET", "org/alerts")); } catch { /* keep what we have */ }
  }
  async function save(e: React.FormEvent) {
    e.preventDefault();
    setBusy("save"); setErr(""); setOk("");
    try {
      await edit("PATCH", "org/alerts", {
        emailOn: f.emailOn, emailMembers: f.emailMembers, emails: lines(f.emails),
        smsOn: f.smsOn, whatsappOn: f.whatsappOn, phones: lines(f.phones),
        includeSimulated: f.includeSimulated, by: myName() || undefined,
      });
      await reload();
      setOk("Saved.");
    } catch (x) { setErr(x instanceof Error ? x.message : "Could not save."); }
    finally { setBusy(null); }
  }
  async function test() {
    setBusy("test"); setErr(""); setOk(""); setTested(null);
    try {
      const r = await edit<{ deliveries: Delivery[] }>("POST", "org/alerts/test", { by: myName() || undefined });
      setTested(r.deliveries);
      await reload();
    } catch (x) { setErr(x instanceof Error ? x.message : "Could not send the test."); }
    finally { setBusy(null); }
  }

  const notReady = (["email", "sms", "whatsapp"] as const).filter(off);

  return (
    <div className={s.fwGrid}>
      <section className={s.teamSection} aria-labelledby="al-who-h">
        <h2 id="al-who-h">Who gets alerts</h2>
        {notReady.length > 0 && (
          <p className={s.editHint} style={{ marginTop: 0 }}>
            {notReady.map((c) => CHANNEL[c]).join(", ")} {notReady.length === 1 ? "is" : "are"} not set up on the server yet,
            so {notReady.length === 1 ? "it is" : "they are"} saved but skipped. The server needs a Resend key for email and a Twilio account for SMS and WhatsApp.
          </p>
        )}
        <form className={s.form} onSubmit={save} style={{ marginTop: 12 }}>
          <fieldset className={s.alertGroup} disabled={!can}>
            <legend>Email</legend>
            <label className={s.alertCheck}><input type="checkbox" checked={f.emailOn} onChange={toggle("emailOn")} /> Send alerts by email</label>
            <label className={s.alertCheck}><input type="checkbox" checked={f.emailMembers} disabled={!f.emailOn} onChange={toggle("emailMembers")} /> Email every owner and admin of this organisation</label>
            <label className={s.field}>
              <span>Other email addresses</span>
              <textarea className={s.alertText} rows={3} value={f.emails} disabled={!f.emailOn}
                onChange={(e) => { setF({ ...f, emails: e.target.value }); setOk(""); }} placeholder="ops@example.com" />
              <small>One per line, up to 5. For people who are not in the console, like a site technician.</small>
            </label>
          </fieldset>

          <fieldset className={s.alertGroup} disabled={!can}>
            <legend>Phone</legend>
            <label className={s.alertCheck}><input type="checkbox" checked={f.smsOn} onChange={toggle("smsOn")} /> SMS</label>
            <label className={s.alertCheck}><input type="checkbox" checked={f.whatsappOn} onChange={toggle("whatsappOn")} /> WhatsApp</label>
            <label className={s.field}>
              <span>Phone numbers</span>
              <textarea className={s.alertText} rows={3} value={f.phones} inputMode="tel"
                onChange={(e) => { setF({ ...f, phones: e.target.value }); setOk(""); }} placeholder="+919812345678" />
              <small>One per line, up to 5, with the country code. WhatsApp sends to the same numbers.</small>
            </label>
          </fieldset>

          <label className={s.alertCheck}>
            <input type="checkbox" checked={f.includeSimulated} disabled={!can} onChange={toggle("includeSimulated")} /> Also alert for the simulated demo docks
          </label>

          {can ? (
            <div className={s.fwHead} style={{ justifyContent: "flex-start" }}>
              <button type="submit" className={s.primaryBtn} disabled={busy !== null}>{busy === "save" ? "Saving…" : "Save"}</button>
              <button type="button" className={s.ghostBtn} disabled={busy !== null} onClick={test}>{busy === "test" ? "Sending…" : "Send a test alert"}</button>
              {ok && <span className={s.check} role="status">{ok}</span>}
            </div>
          ) : <p className={s.editHint}>Only admins and owners can change alerts.</p>}
          {err && <p className={s.editErr} role="alert">{err}</p>}
          {tested && (
            <ul className={s.cmdList} aria-label="Test results">
              {tested.map((d) => (
                <li key={d.channel + d.recipient} data-status={d.status === "sent" ? "done" : "failed"}>
                  <span><b>{CHANNEL[d.channel] ?? d.channel}</b> to {d.recipient}: {d.status}</span>
                  {d.detail && <span>{d.detail}</span>}
                </li>
              ))}
            </ul>
          )}
          {st.updatedBy && st.updatedAt && <p className={s.editHint}>Last changed by {st.updatedBy}, {ago(Date.parse(st.updatedAt))}.</p>}
        </form>
      </section>

      <section className={s.teamSection} aria-labelledby="al-log-h">
        <h2 id="al-log-h">Recent alerts</h2>
        {data.log.length === 0 ? (
          <p className={s.editHint}>Nothing sent yet.</p>
        ) : (
          <ul className={s.cmdList}>
            {data.log.map((l) => (
              <li key={l.alertId + l.channel + l.recipient} data-status={l.status === "sent" ? "done" : "failed"}>
                <span>
                  <b>{l.title}</b>{l.siteId ? <> at <a href={`/console/${l.siteId}`}>{l.siteId}</a></> : null}
                </span>
                <span>{CHANNEL[l.channel] ?? l.channel} to {l.recipient}: {l.status}, {ago(Date.parse(l.at))}</span>
                {l.detail && l.status !== "sent" && <span>{l.detail}</span>}
              </li>
            ))}
          </ul>
        )}
      </section>
    </div>
  );
}
