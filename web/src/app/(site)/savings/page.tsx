import type { Metadata } from "next";
import { Savings } from "@/components/site/Savings";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = { title: "Savings calculator" };

export default function SavingsPage() {
  return (
    <div className="wrap">
      <header className={s.pageHead}>
        <h1>What dust is costing a roof.</h1>
        <p>Cleaning on a calendar either wastes water or leaves dust on for weeks. Nexify cleans when the loss pays for the clean.</p>
      </header>
      <section className={s.section} style={{ paddingTop: 40 }}><Savings /></section>
    </div>
  );
}
