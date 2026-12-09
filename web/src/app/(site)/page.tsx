import type { Metadata } from "next";
import Link from "next/link";
import { headers } from "next/headers";
import { SITE_URL } from "@/lib/site";
import { Hero } from "@/components/site/Hero";
import { CauseExplorer } from "@/components/site/CauseExplorer";
import s from "@/components/site/site.module.css";

export const metadata: Metadata = {
  title: { absolute: "Nexify: solar fault diagnosis and panel cleaning robot" },
  description:
    "For installers and O&M teams in India: a rooftop dock that names why output dropped (dust, shade, wiring or cloud) and cleans panels only when dust is the cause.",
  alternates: { canonical: "/" },
};

const LD = {
  "@context": "https://schema.org",
  "@graph": [
    {
      "@type": "Organization",
      "@id": `${SITE_URL}/#org`,
      name: "Team Nexify",
      url: SITE_URL,
      logo: `${SITE_URL}/icon.svg`,
      parentOrganization: { "@type": "CollegeOrUniversity", name: "Rizvi College of Engineering", address: { "@type": "PostalAddress", addressLocality: "Mumbai", addressCountry: "IN" } },
    },
    {
      "@type": "Product",
      name: "Nexify dock",
      description: "A rooftop solar dock that names the cause of lost output (dust, shade, wiring or cloud) and cleans the panels with a rail robot when dust is the cause.",
      brand: { "@id": `${SITE_URL}/#org` },
      category: "Solar panel monitoring and cleaning",
      image: `${SITE_URL}/media/og.jpg`,
    },
    { "@type": "WebSite", name: "Nexify", url: SITE_URL, publisher: { "@id": `${SITE_URL}/#org` } },
  ],
};

export default async function Home() {
  const nonce = (await headers()).get("x-nonce") ?? undefined;
  return (
    <>
      <script type="application/ld+json" nonce={nonce} dangerouslySetInnerHTML={{ __html: JSON.stringify(LD).replace(/</g, "\\u003c") }} />
      <Hero />

      <section className={`wrap ${s.section}`} aria-labelledby="causes-title">
        <div className={s.causes}>
          <div className={s.causesHead}>
            <h2 id="causes-title">A drop in output can mean four different things.</h2>
            <p>
              Your monitoring app shows that the number fell. It can&rsquo;t tell you why. So panels get cleaned on a
              calendar or not at all, and a loose connector stays loose until someone reads the bill.
            </p>
          </div>
          <CauseExplorer />
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-labelledby="day-title">
        <div className={s.dayWrap}>
          <div className={s.dayHead}>
            <h2 id="day-title">One day at a dusty site</h2>
            <p>The dock reads its sensors every ten seconds. This is what it logged, condensed to the moments that mattered.</p>
            <p className={s.dayNote}>Simulated example. Times are illustrative.</p>
          </div>
          <ol className={s.dayLog}>
            <li><time>06:40</time><p>Sun up. The panel makes what the clean reference cell says the light allows. Nothing to do.</p></li>
            <li><time>11:00</time><p>The twin cell, which gets as dusty as the panel, reads <b>88%</b> of the clean cell. The optical dust sensor rises too.</p></li>
            <li><time>11:10</time><p>Sky data says the sky is clear. Two independent sources agree the light is normal, so the loss is on the glass, not in the sky.</p></li>
            <li><time>11:20</time><p><b>Verdict: dust.</b> It doesn&rsquo;t clean in full sun. The clean is booked for the dusk window.</p></li>
            <li><time>18:15</time><p>The brush goes out and back, dry. The dust sensor checks the glass. A mist pass runs only if dust stuck.</p></li>
            <li><time>Next day</time><p>Output is compared with what the sun allowed. It&rsquo;s back, so the case closes as dust. If it hadn&rsquo;t come back, the verdict would be revised and the console would say so.</p></li>
          </ol>
        </div>
        <p className={s.more}><Link href="/how-it-works">Read the rules it follows</Link></p>
      </section>

      <section className={s.consoleBand} aria-labelledby="console-title">
        <div className="wrap">
          <div className={s.consoleHead}>
            <h2 id="console-title">The console sorts your roofs by money lost per day.</h2>
            <p>Open it in the morning and the top row is the roof to deal with first.</p>
          </div>
          <figure className={s.shot}>
            <picture>
              <source type="image/avif" srcSet="/media/console-fleet-v2-800.avif 800w, /media/console-fleet-v2-1400.avif 1400w" sizes="(min-width: 1240px) 1160px, 100vw" />
              <img src="/media/console-fleet-v2-800.webp" srcSet="/media/console-fleet-v2-800.webp 800w, /media/console-fleet-v2-1400.webp 1400w"
                sizes="(min-width: 1240px) 1160px, 100vw" width={1400} height={875} loading="lazy" decoding="async"
                alt="The Nexify fleet console. Tiles show 10 sites, 4 needing attention, rupees lost a day and energy made today. Below, a table lists each site with its verdict (wiring, dust, shade, cloud or healthy), energy made, rupees lost per day and what happens next." />
            </picture>
            <figcaption>Screenshot of the console, running on the simulated demo fleet.</figcaption>
          </figure>
          <ul className={s.points}>
            <li><b>Every row says what happens next.</b> Dust goes to the robot. Cloud needs nothing. A technician is sent only for a named fault.</li>
            <li><b>Every clean is checked.</b> The next morning&rsquo;s output is compared with expected. If it didn&rsquo;t come back, the verdict changes.</li>
            <li><b>You can show the customer why.</b> Each case keeps the four sensor readings and the I–V curve behind it.</li>
          </ul>
          <div className={s.ctaRow}>
            <Link href="/console" className="btn btn-primary btn-arrow">See the demo fleet</Link>
            <Link href="/installers" className="btn btn-quiet">What installers get</Link>
          </div>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-labelledby="scale-title">
        <h2 id="scale-title" className={s.ledgerTitle}>Why we started</h2>
        <div className={s.ledger}>
          <div className={s.ledgerRow}>
            <p className={s.ledgerNum}>41.9 lakh</p>
            <div>
              <p className={s.ledgerText}>rooftop systems installed under PM Surya Ghar. Most have nobody checking their output.</p>
              <p className={s.ledgerSrc}>MNRE, reply to the Rajya Sabha, 5 August 2026.</p>
            </div>
          </div>
          <div className={s.ledgerRow}>
            <p className={s.ledgerNum}>237–315 kWh</p>
            <div>
              <p className={s.ledgerText}>lost to dust each year by an average 3.55 kW home, even when it&rsquo;s cleaned every month.</p>
              <p className={s.ledgerSrc}><span className={s.estimate}>Our estimate</span>5.5% average soiling × 1,200–1,600 kWh per kW a year. To be measured in the Stage 3 pilot.</p>
            </div>
          </div>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-labelledby="parts-title">
        <div className={s.kit}>
          <h2 id="parts-title">What goes on the roof</h2>
          <dl className={s.kitList}>
            <div><dt>Sensor head</dt><dd>Clamped to the panel frame at the panel&rsquo;s exact tilt. Two reference cells, a dust sensor, a temperature probe and the I–V tracer.</dd></div>
            <div><dt>Rail robot</dt><dd>A soft brush carriage that parks on its rails and moves only when told to. Dry pass first, mist only if dust sticks.</dd></div>
            <div><dt>Control box</dt><dd>A wall screen that shows the verdict and the next action. The same data goes to the web console.</dd></div>
          </dl>
          <p className={s.more}><Link href="/product">Specs, and the dock in 3D</Link></p>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-label="Project status">
        <p className={s.honest}>
          Where we are: a working Stage 3 prototype on a 25 W panel at Rizvi College, Mumbai. Anything marked as an estimate
          or a target is a design value we&rsquo;re still measuring. We&rsquo;re looking for installers and housing societies to run field pilots.
        </p>
      </section>

      <section className={s.band} aria-labelledby="band-title" data-flush>
        <div className={`wrap ${s.bandIn}`}>
          <div>
            <h2 id="band-title">Put Nexify on ten of your roofs.</h2>
            <p>Tell us about your sites. We&rsquo;ll reply with a pilot plan and what it would cost.</p>
          </div>
          <Link href="/pilot" className="btn btn-primary btn-arrow">Plan a 10-roof pilot</Link>
        </div>
      </section>
    </>
  );
}
