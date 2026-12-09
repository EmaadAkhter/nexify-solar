"use client";
// Pilot request. Each field is checked next to itself when the person leaves
// it and again on send; what they typed is always kept, including after a
// failed send. States: idle, sending (button busy), sent, error.
import { useRef, useState } from "react";
import s from "./site.module.css";

type Errors = Partial<Record<"name" | "email" | "sites", string>>;

function check(f: FormData): Errors {
  const e: Errors = {};
  const name = String(f.get("name") ?? "").trim();
  const email = String(f.get("email") ?? "").trim();
  const sites = String(f.get("sites") ?? "").trim();
  if (!name) e.name = "Enter your name.";
  if (!email) e.email = "Enter an email address so we can reply.";
  else if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email)) e.email = "Enter an email address like name@company.in.";
  if (sites && (!/^\d+$/.test(sites) || +sites < 1)) e.sites = "Enter a whole number of rooftops, 1 or more.";
  return e;
}

export function PilotForm() {
  const form = useRef<HTMLFormElement>(null);
  const [state, setState] = useState<"idle" | "sending" | "sent" | "error">("idle");
  const [msg, setMsg] = useState("");
  const [errors, setErrors] = useState<Errors>({});

  function blur(field: keyof Errors) {
    if (!form.current) return;
    const e = check(new FormData(form.current));
    setErrors((cur) => ({ ...cur, [field]: e[field] }));
  }

  async function submit(ev: React.FormEvent<HTMLFormElement>) {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget);
    const e = check(fd);
    setErrors(e);
    if (Object.keys(e).length) {
      const first = Object.keys(e)[0];
      ev.currentTarget.querySelector<HTMLElement>(`[name="${first}"]`)?.focus();
      return;
    }
    setState("sending");
    const r = await fetch("/api/pilot", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(Object.fromEntries(fd.entries())) }).catch(() => null);
    const j = r ? await r.json().catch(() => ({})) : {};
    if (r?.ok) { setState("sent"); setMsg("We'll reply by email within two working days."); }
    else { setState("error"); setMsg(j.error ?? "The request didn't reach us. Check your connection and send it again; what you typed is still here."); }
  }

  if (state === "sent") {
    return (
      <div className={s.sent} role="status">
        <h2>Pilot request sent</h2>
        <p>{msg}</p>
      </div>
    );
  }

  const err = (k: keyof Errors) => errors[k]
    ? { "aria-invalid": true as const, "aria-describedby": `${k}-err` }
    : {};
  const busy = state === "sending";

  return (
    <form ref={form} className={s.form} onSubmit={submit} noValidate>
      <fieldset disabled={busy} className="sr-reset">
        <div className={s.formRow}>
          <div className={s.field}>
            <label htmlFor="name">Your name</label>
            <input id="name" name="name" required autoComplete="name" onBlur={() => blur("name")} {...err("name")} />
            {errors.name && <p id="name-err" className={s.err}>{errors.name}</p>}
          </div>
          <div className={s.field}>
            <label htmlFor="company">Company or society <small>(optional)</small></label>
            <input id="company" name="company" autoComplete="organization" />
          </div>
        </div>
        <div className={s.formRow}>
          <div className={s.field}>
            <label htmlFor="email">Email</label>
            <input id="email" name="email" type="email" required autoComplete="email" inputMode="email" onBlur={() => blur("email")} {...err("email")} />
            {errors.email && <p id="email-err" className={s.err}>{errors.email}</p>}
          </div>
          <div className={s.field}>
            <label htmlFor="phone">Phone <small>(optional)</small></label>
            <input id="phone" name="phone" type="tel" autoComplete="tel" />
          </div>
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
          <div className={s.field}>
            <label htmlFor="sites">Rooftops you look after <small>(optional)</small></label>
            <input id="sites" name="sites" inputMode="numeric" onBlur={() => blur("sites")} {...err("sites")} />
            {errors.sites && <p id="sites-err" className={s.err}>{errors.sites}</p>}
          </div>
        </div>
        <div className={s.field}>
          <label htmlFor="message">Anything we should know <small>(optional)</small></label>
          <textarea id="message" name="message" rows={4} aria-describedby="message-hint" />
          <small id="message-hint">Cities, system sizes, the problems you see most.</small>
        </div>
        <button className="btn btn-primary" aria-busy={busy}>{busy ? "Sending request…" : "Send pilot request"}</button>
      </fieldset>
      {state === "error" && <p className={`${s.formMsg} ${s.formError}`} role="alert">{msg}</p>}
    </form>
  );
}
