"use client";
import { useRouter } from "next/navigation";
import { useEffect, useState } from "react";
import s from "./console.module.css";

type Found = { code: string; deviceId: string; kind: string | null; fw: string | null; lastSeen: number | null };

/** Format what the person types as XXXX-XXXX (Crockford base32, like the box shows). */
function formatCode(raw: string) {
  const c = raw.toUpperCase().replace(/[^0-9A-Z]/g, "").slice(0, 8);
  return c.length > 4 ? `${c.slice(0, 4)}-${c.slice(4)}` : c;
}

export function AddDevice({ initialCode, sites }: { initialCode: string; sites: { id: string; name: string }[] }) {
  const router = useRouter();
  const [code, setCode] = useState(formatCode(initialCode));
  const [found, setFound] = useState<Found | null>(null);
  const [mode, setMode] = useState<"existing" | "new">(sites.length ? "existing" : "new");
  const [siteId, setSiteId] = useState(sites[0]?.id ?? "");
  const [site, setSite] = useState({ name: "", city: "", systemKw: "", tariffInr: "7" });
  const [name, setName] = useState("Roof dock");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");

  async function lookUp(c = code) {
    setError(""); setFound(null);
    if (c.replace("-", "").length !== 8) { setError("The code has 8 characters, like 7KQ4-M2XD."); return; }
    setBusy(true);
    const r = await fetch(`/api/console/peek?code=${encodeURIComponent(c)}`);
    const j = await r.json().catch(() => ({}));
    setBusy(false);
    if (r.ok) setFound(j as Found); else setError(j.error ?? "Could not look that code up.");
  }

  // A QR scan lands here with ?code=…: look it up straight away.
  useEffect(() => { if (initialCode) void lookUp(formatCode(initialCode)); }, []); // eslint-disable-line react-hooks/exhaustive-deps

  async function claim(e: React.FormEvent) {
    e.preventDefault();
    if (!found) return;
    setError(""); setBusy(true);
    const body = mode === "existing" ? { code: found.code, siteId, name } :
      { code: found.code, name, site: { name: site.name, city: site.city, systemKw: Number(site.systemKw) || undefined, tariffInr: Number(site.tariffInr) || undefined } };
    const r = await fetch("/api/console/claim", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify(body) });
    const j = await r.json().catch(() => ({}));
    setBusy(false);
    if (r.ok && j.siteId) router.push(`/console/${j.siteId}`);
    else setError(j.error ?? "Could not add the dock.");
  }

  return (
    <div className={s.addFlow}>
      <ol className={s.flowSteps} aria-label="Steps">
        <li data-state={found ? "done" : "now"}>Code</li>
        <li data-state={found ? "now" : "next"}>Site</li>
      </ol>

      <form className={s.form} onSubmit={(e) => { e.preventDefault(); void lookUp(); }}>
        <label className={s.field}>
          <span>Claim code from the box</span>
          <input className={s.codeInput} value={code} onChange={(e) => { setCode(formatCode(e.target.value)); setFound(null); }}
            placeholder="7KQ4-M2XD" autoComplete="off" spellCheck={false} inputMode="text" aria-describedby="code-help" required />
          <small id="code-help">Valid for 15 minutes. O and I are read as 0 and 1.</small>
        </label>
        {!found && <button type="submit" className={s.primaryBtn} disabled={busy}>{busy ? "Looking…" : "Find the dock"}</button>}
      </form>

      {found && (
        <form className={s.form} onSubmit={claim}>
          <div className={s.found}>
            <span className={`cell ${s.foundMark}`} aria-hidden />
            <div>
              <b>{found.deviceId}</b>
              <span>{found.kind ?? "dock"}{found.fw ? `, firmware ${found.fw}` : ""}{found.lastSeen ? ", reporting" : ", no data yet"}</span>
            </div>
          </div>

          <label className={s.field}>
            <span>Name on the site</span>
            <input value={name} onChange={(e) => setName(e.target.value)} maxLength={60} required />
          </label>

          <fieldset className={s.choice}>
            <legend>Site</legend>
            {sites.length > 0 && (
              <label><input type="radio" name="mode" checked={mode === "existing"} onChange={() => setMode("existing")} /> An existing site</label>
            )}
            <label><input type="radio" name="mode" checked={mode === "new"} onChange={() => setMode("new")} /> A new site</label>
          </fieldset>

          {mode === "existing" ? (
            <label className={s.field}>
              <span>Site</span>
              <select value={siteId} onChange={(e) => setSiteId(e.target.value)}>
                {sites.map((x) => <option key={x.id} value={x.id}>{x.name}</option>)}
              </select>
            </label>
          ) : (
            <div className={s.fieldGrid}>
              <label className={s.field}><span>Site name</span>
                <input value={site.name} onChange={(e) => setSite({ ...site, name: e.target.value })} maxLength={80} required placeholder="Sharma residence" /></label>
              <label className={s.field}><span>City</span>
                <input value={site.city} onChange={(e) => setSite({ ...site, city: e.target.value })} maxLength={60} placeholder="Pune" /></label>
              <label className={s.field}><span>System size, kW</span>
                <input value={site.systemKw} onChange={(e) => setSite({ ...site, systemKw: e.target.value })} inputMode="decimal" placeholder="5" /></label>
              <label className={s.field}><span>Tariff, ₹ per kWh</span>
                <input value={site.tariffInr} onChange={(e) => setSite({ ...site, tariffInr: e.target.value })} inputMode="decimal" /></label>
            </div>
          )}
          <button type="submit" className={s.primaryBtn} disabled={busy}>{busy ? "Adding…" : "Add to site"}</button>
        </form>
      )}
      {error && <p className={s.formError} role="alert">{error}</p>}
    </div>
  );
}
