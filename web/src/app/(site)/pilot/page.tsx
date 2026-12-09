import type { Metadata } from "next";
import { PilotForm } from "@/components/site/PilotForm";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = {
  title: "Request a pilot",
  description:
    "Run a Nexify pilot on your rooftops: sensor heads on a handful of systems, robots where rows allow, the console, and a report of every case after 60 days.",
  alternates: { canonical: "/pilot" },
};

export default function Pilot() {
  return (
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
          <p className={s.kicker}>Pilot</p>
          <h1>Run a pilot on your roofs.</h1>
          <p className={s.lead}>We fit sensor heads on a handful of your systems, and robots where the rows allow. You get the console and a report of every case after 60 days.</p>
        </div>
      </header>
      <section className={`wrap ${s.sectionTight}`} aria-label="Pilot request form"><PilotForm /></section>
    </>
  );
}
