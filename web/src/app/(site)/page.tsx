import type { Metadata } from "next";
import Link from "next/link";
import { headers } from "next/headers";
import { SITE_URL } from "@/lib/site";
import { Hero } from "@/components/site/Hero";
import { CauseExplorer } from "@/components/site/CauseExplorer";
import { RoofStory } from "@/components/site/roof/RoofStory";
import { LoopSteps } from "@/components/site/LoopSteps";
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
            <p className={s.label}>The problem</p>
            <h2 id="causes-title">One number, four possible causes.</h2>
            <p>
              A generation app shows that output fell, never why. So panels get cleaned on a calendar or not at all, and faults
              sit unfixed until the next bill.
            </p>
          </div>
          <CauseExplorer />
        </div>
      </section>

      <RoofStory />

      <section className={`wrap ${s.section}`} aria-labelledby="loop-title">
        <div className={s.sectionHead}>
          <p className={s.label}>The loop</p>
          <h2 id="loop-title">Sense, diagnose, decide, act. Every ten seconds.</h2>
          <p>The dock keeps asking how much power this roof should be making right now, and acts only when the answer is clearly different and it knows why.</p>
        </div>
        <LoopSteps />
        <p className={s.more}><Link href="/how-it-works">How it decides, layer by layer</Link></p>
      </section>

      <section className={s.consoleBand} aria-labelledby="console-title">
        <div className={`wrap ${s.consoleGrid}`}>
          <div>
            <p className={s.label}>The console</p>
            <h2 id="console-title">A fleet list ranked by rupees lost.</h2>
            <ul className={s.list}>
              <li><b>The cause and the next step on every row</b><span>Dust is cleaned by the robot. Cloud needs nothing. A technician goes out only for a named fault.</span></li>
              <li><b>Proof that the clean worked</b><span>Every clean is checked the next morning. If output doesn&rsquo;t come back, the verdict is revised.</span></li>
              <li><b>Evidence you can show the customer</b><span>The four reference layers and the I–V curve behind each case.</span></li>
            </ul>
            <div className={s.ctaRow}>
              <Link href="/console" className="btn btn-primary btn-arrow">Open the demo console</Link>
              <Link href="/installers" className="btn btn-quiet">See what installers get</Link>
            </div>
          </div>
          <figure className={s.shot}>
            <picture>
              <source type="image/avif" srcSet="/media/console-fleet-800.avif 800w, /media/console-fleet-1400.avif 1400w" sizes="(min-width: 1024px) 680px, 100vw" />
              <img src="/media/console-fleet-800.webp" srcSet="/media/console-fleet-800.webp 800w, /media/console-fleet-1400.webp 1400w"
                sizes="(min-width: 1024px) 680px, 100vw" width={1400} height={1000} loading="lazy" decoding="async"
                alt="The Nexify fleet console: a heading says how many sites need something today, and a table lists each site with its verdict (shade or dust), energy made today, rupees lost per day and what happens next." />
            </picture>
            <figcaption>Screenshot of the console, running on the simulated demo fleet.</figcaption>
          </figure>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-labelledby="scale-title">
        <div className={s.sectionHead}>
          <p className={s.label}>The scale</p>
          <h2 id="scale-title">Millions of new roofs, and nobody watching them.</h2>
        </div>
        <div className={s.ledger}>
          <div className={s.ledgerRow}>
            <p className={s.ledgerNum}>41.9 lakh</p>
            <div>
              <p className={s.ledgerText}>rooftop systems installed under PM Surya Ghar, most with no one checking their output.</p>
              <p className={s.ledgerSrc}>MNRE, reply to the Rajya Sabha, 5 August 2026.</p>
            </div>
          </div>
          <div className={s.ledgerRow}>
            <p className={s.ledgerNum}>237–315 kWh</p>
            <div>
              <p className={s.ledgerText}>a year lost to dust by an average 3.55 kW home, even when it is cleaned every month.</p>
              <p className={s.ledgerSrc}><span className={s.estimate}>Our estimate</span>5.5% average soiling × 1,200–1,600 kWh per kW a year. To be measured in the Stage 3 pilot.</p>
            </div>
          </div>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-labelledby="parts-title">
        <div className={s.partsWrap}>
          <figure className={s.partsFig}>
            <picture>
              <source type="image/avif" srcSet="/media/dock-parts-800.avif 800w, /media/dock-parts-1400.avif 1400w" sizes="(min-width: 1024px) 640px, 100vw" />
              <img src="/media/dock-parts-800.webp" srcSet="/media/dock-parts-800.webp 800w, /media/dock-parts-1400.webp 1400w"
                sizes="(min-width: 1024px) 640px, 100vw" width={1400} height={1050} loading="lazy" decoding="async"
                alt="3D drawing of the dock pulled apart: the yellow brush carriage lifted off its rails, the sensor head with its two reference cells raised above the dock, and the control box beside it." />
            </picture>
          </figure>
          <div>
            <p className={s.label}>The hardware</p>
            <h2 id="parts-title">Three parts, no effort from the owner.</h2>
            <ol className={`${s.parts} ${s.sectionTight}`}>
              <li className={`cell ${s.part}`}>
                <h3>Sensor head</h3>
                <p>On the panel frame at the panel&rsquo;s exact tilt: reference cells, dust sensor, temperature and the I–V tracer.</p>
              </li>
              <li className={`cell ${s.part}`}>
                <h3>Rail robot</h3>
                <p>A soft brush carriage that lives on the rails and cleans only when told to: dry pass first, a mist only if dust sticks.</p>
              </li>
              <li className={`cell ${s.part}`}>
                <h3>Control box and console</h3>
                <p>A wall screen with the verdict and the action, and a web console for installers and O&amp;M teams.</p>
              </li>
            </ol>
            <p className={s.more}><Link href="/product">Turn the dock over in 3D, with specs</Link></p>
          </div>
        </div>
      </section>

      <section className={`wrap ${s.section}`} aria-label="Project status">
        <p className={s.honest}>
          Where we are: a working Stage 3 prototype on a 25 W panel at Rizvi College, Mumbai. Figures marked as estimates or
          targets are design values we are measuring now. We are looking for installers and housing societies to run field pilots.
        </p>
      </section>

      <section className={s.band} aria-labelledby="band-title" data-flush>
        <div className={`wrap ${s.bandIn}`}>
          <div>
            <h2 id="band-title">Put Nexify on ten of your roofs.</h2>
            <p>Tell us about your sites. We&rsquo;ll come back with a pilot plan and what it would cost.</p>
          </div>
          <Link href="/pilot" className="btn btn-primary btn-arrow">Request a pilot</Link>
        </div>
      </section>
    </>
  );
}
