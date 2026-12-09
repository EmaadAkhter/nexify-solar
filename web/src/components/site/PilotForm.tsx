"use client";
import { useState } from "react";
import s from "./site.module.css";

export function PilotForm() {
  const [state, setState] = useState<"idle" | "sending" | "sent" | "error">("idle");
  const [msg, setMsg] = useState("");
  async function submit(e: React.FormEvent<HTMLFormElement>) {
    e.preventDefault();
    setState("sending");
    const data = Object.fromEntries(new FormData(e.currentTarget).entries());
    const r = await fetch("/api/pilot", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(data) }).catch(() => null);
    const j = r ? await r.json().catch(() => ({})) : {};
    if (r?.ok) { setState("sent"); setMsg("Request sent. We'll reply by email within two working days."); }
    else { setState("error"); setMsg(j.error ?? "Couldn't send the request. Check your connection and try again."); }
  }
  if (state === "sent") return <p className={s.formMsg}><b>{msg}</b></p>;
  return (
    <form className={s.form} onSubmit={submit}>
      <div className={s.formRow}>
        <div className={s.field}><label htmlFor="name">Your name</label><input id="name" name="name" required autoComplete="name" /></div>
        <div className={s.field}><label htmlFor="company">Company or society</label><input id="company" name="company" autoComplete="organization" /></div>
      </div>
      <div className={s.formRow}>
        <div className={s.field}><label htmlFor="email">Email</label><input id="email" name="email" type="email" required autoComplete="email" /></div>
        <div className={s.field}><label htmlFor="phone">Phone (optional)</label><input id="phone" name="phone" type="tel" autoComplete="tel" /></div>
      </div>
      <div className={s.formRow}>
        <div className={s.field}>
          <label htmlFor="role">You are</label>
          <select id="role" name="role" defaultValue="installer">
            <option value="installer">An installer or EPC</option>
            <option value="vendor">A PM Surya Ghar vendor</option>
            <option value="om">An O&amp;M contractor</option>
            <option value="society">A housing society</option>
            <option value="owner">A building owner</option>
          </select>
        </div>
        <div className={s.field}><label htmlFor="sites">Rooftops you look after</label><input id="sites" name="sites" type="number" min={1} /></div>
      </div>
      <div className={s.field}><label htmlFor="message">Anything we should know</label><textarea id="message" name="message" rows={4} placeholder="Cities, system sizes, the problems you see most" /></div>
      <button className="btn btn-primary" disabled={state === "sending"}>{state === "sending" ? "Sending…" : "Send pilot request"}</button>
      {state === "error" && <p className={s.formMsg} role="alert">{msg}</p>}
    </form>
  );
}
