import type { Metadata } from "next";
import { PilotForm } from "@/components/site/PilotForm";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = { title: "Request a pilot" };

export default function Pilot() {
  return (
    <div className="wrap">
      <header className={s.pageHead}>
        <h1>Run a pilot on your roofs.</h1>
        <p>We fit sensor heads on a handful of your systems, and robots where the rows allow. You get the console and a report of every case after 60 days.</p>
      </header>
      <section className={s.section} style={{ paddingTop: 40 }}><PilotForm /></section>
    </div>
  );
}
