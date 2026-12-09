import type { Metadata } from "next";
import { Savings } from "@/components/site/Savings";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = {
  title: "Dust loss calculator",
  description:
    "Estimate what dust costs a rooftop solar system in your city each year, and how much cleaning only when it pays would recover. Based on the IIT Gandhinagar study.",
  alternates: { canonical: "/savings" },
};

export default function SavingsPage() {
  return (
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
          <p className={s.kicker}>Calculator</p>
          <h1>What dust is costing a roof.</h1>
          <p className={s.lead}>Cleaning on a calendar either wastes water or leaves dust on for weeks. Nexify cleans when the loss pays for the clean.</p>
        </div>
      </header>
      <section className={`wrap ${s.sectionTight}`} aria-label="Calculator"><Savings /></section>
    </>
  );
}
