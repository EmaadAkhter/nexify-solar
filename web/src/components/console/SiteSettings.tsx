"use client";
// "Edit site": name, city, size, tariff and location, saved to the backend.
import { useRouter } from "next/navigation";
import { useState } from "react";
import { edit } from "@/lib/edit";
import s from "./console.module.css";

interface Props { id: string; name: string; city: string; systemKw: number; tariff: number; lat?: number | null; lon?: number | null }

export function SiteSettings(p: Props) {
  const router = useRouter();
  const [open, setOpen] = useState(false);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState("");
  const [f, setF] = useState({
    name: p.name, city: p.city, systemKw: String(p.systemKw), tariffInr: String(p.tariff),
    lat: p.lat == null ? "" : String(p.lat), lon: p.lon == null ? "" : String(p.lon),
  });
  const set = (k: keyof typeof f) => (e: React.ChangeEvent<HTMLInputElement>) => setF({ ...f, [k]: e.target.value });
  const num = (v: string) => (v.trim() === "" ? undefined : Number(v));

  async function save(e: React.FormEvent) {
    e.preventDefault();
    setBusy(true); setErr("");
    try {
      await edit("PATCH", `sites/${p.id}`, {
        name: f.name, city: f.city, systemKw: num(f.systemKw), tariffInr: num(f.tariffInr), lat: num(f.lat), lon: num(f.lon),
      });
      setOpen(false);
      router.refresh();
    } catch (x) {
      setErr(x instanceof Error ? x.message : "Could not save.");
    } finally { setBusy(false); }
  }

  if (!open) return <button type="button" className={s.ghostBtn} onClick={() => setOpen(true)}>Edit site</button>;
  return (
    <form className={s.editForm} onSubmit={save}>
      <h2>Edit site</h2>
      <div className={s.editGrid}>
        <label>Name<input value={f.name} onChange={set("name")} required maxLength={80} /></label>
        <label>City<input value={f.city} onChange={set("city")} maxLength={60} /></label>
        <label>System size, kW<input inputMode="decimal" value={f.systemKw} onChange={set("systemKw")} /></label>
        <label>Tariff, ₹ per kWh<input inputMode="decimal" value={f.tariffInr} onChange={set("tariffInr")} /></label>
        <label>Latitude<input inputMode="decimal" value={f.lat} onChange={set("lat")} placeholder="18.52" /></label>
        <label>Longitude<input inputMode="decimal" value={f.lon} onChange={set("lon")} placeholder="73.86" /></label>
      </div>
      <p className={s.editHint}>Size and tariff set the rupee figures. Location sets the sun model used for the clear-sky line.</p>
      {err && <p className={s.editErr} role="alert">{err}</p>}
      <div className={s.editActions}>
        <button type="submit" className={s.primaryBtn} disabled={busy}>{busy ? "Saving…" : "Save"}</button>
        <button type="button" className={s.ghostBtn} onClick={() => { setOpen(false); setErr(""); }}>Cancel</button>
      </div>
    </form>
  );
}
