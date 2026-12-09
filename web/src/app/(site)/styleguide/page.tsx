import type { Metadata } from "next";
import Link from "next/link";
import s from "@/components/site/site.module.css";
import g from "./sg.module.css";

export const metadata: Metadata = {
  title: "Design tokens and component states",
  description: "The Nexify token sheet: colours with contrast ratios, type, spacing, shape and motion, and every state of the buttons, fields and chips used on the site.",
  robots: { index: false, follow: false },
  alternates: { canonical: "/styleguide" },
};

// [token, value, use, contrast on --paper, contrast on --night]
const COLORS: [string, string, string, number, number][] = [["paper", "#f5f2eb", "Page background", 1.0, 14.87], ["paper-2", "#ebe6db", "Band background", 1.11, 13.36], ["paper-3", "#ded7c8", "Chips", 1.28, 11.61], ["white", "#fffdf8", "Cards, inputs", 1.1, 16.36], ["ink", "#201e1b", "Text, headings", 14.87, 1.0], ["ink-2", "#4a453e", "Secondary text", 8.49, 1.75], ["ink-3", "#5d574e", "Small print", 6.39, 2.33], ["cell", "#1c3478", "Panel blue, 3D model only", 10.37, 1.43], ["cell-2", "#27459a", "Panel blue, 3D model only", 7.81, 1.9], ["line", "#d9d2c4", "Dividers", 1.34, 11.06], ["line-strong", "#958d7f", "Input and quiet-button borders", 2.94, 5.06], ["sun", "#f2a900", "Primary action", 1.8, 8.27], ["sun-hover", "#ffbe1f", "Primary hover", 1.49, 10.01], ["sun-press", "#d99600", "Primary pressed", 2.26, 6.58], ["sun-ink", "#6b4700", "Amber text on light", 7.43, 2.0], ["danger", "#b3261e", "Errors", 5.85, 2.54], ["night", "#201e1b", "Hero, footer, closing band", 14.87, 1.0], ["night-2", "#2b2824", "Raised on night", 13.12, 1.13], ["night-3", "#36322d", "Raised on charcoal", 11.38, 1.31], ["night-line", "#4a453e", "Lines on night", 8.49, 1.75], ["on-night", "#f5f2eb", "Text on night", 1.0, 14.87], ["on-night-2", "#c8c1b3", "Secondary on night", 1.6, 9.29], ["sun-night", "#f5b83a", "Amber on night", 1.59, 9.34], ["c-cloud", "#1b64b8", "Cause: cloud", 5.27, 2.82], ["c-dust", "#8f6000", "Cause: dust", 4.89, 3.04], ["c-shade", "#6a4ce2", "Cause: shade", 5.02, 2.97], ["c-wiring", "#c62f30", "Cause: wiring", 4.88, 3.05], ["v-healthy", "#0b7a53", "Healthy", 4.79, 3.11], ["v-healthy-ink", "#075c3e", "Built tag text", 7.2, 2.07]];

const SPACE = [["s-1", 4], ["s-2", 8], ["s-3", 12], ["s-4", 16], ["s-5", 24], ["s-6", 32], ["s-7", 48], ["s-8", 64], ["s-9", 96], ["s-10", 128]] as const;
const SPACE_CLASS = ["w1", "w2", "w3", "w4", "w5", "w6", "w7", "w8", "w9", "w10"] as const;

export default function Styleguide() {
  return (
    <>
      <header className={s.plate}>
        <div className={`wrap ${s.plateIn}`}>
          <p className={s.kicker}>Token sheet</p>
          <h1>Design tokens and component states</h1>
          <p className={s.lead}>Every value on the site comes from this sheet (src/app/globals.css). Not linked from the site and not indexed.</p>
        </div>
      </header>
      <div className="wrap">
        <section className={s.sectionTight} aria-labelledby="c-title">
          <h2 id="c-title" className={s.sectionHead}>Colour</h2>
          <ul className={g.sheet}>
            {COLORS.map(([n, h, use, onPaper, onNight]) => (
              <li key={n} className={g.tok}>
                <div className={`${g.chip} ${g[`sw-${n}`]}`} />
                <div className={g.tokBody}>
                  <code>--{n}</code> <span>{h}</span>
                  <p>{use}</p>
                  <p>Contrast: {onPaper}:1 on paper, {onNight}:1 on night</p>
                </div>
              </li>
            ))}
          </ul>
          <p className={s.tableNote}>Text pairs used on the site all reach 4.5:1 or more. Amber (--sun) is a fill behind ink text (8.9:1), never text on paper; --sun-ink is the amber for text.</p>
        </section>

        <section className={s.section} aria-labelledby="t-title">
          <h2 id="t-title" className={s.sectionHead}>Type: Archivo, one family</h2>
          <div className={g.scale}>
            <p className={g.h1}>--t-h1 · Find out why a roof is making less</p>
            <p className={g.h2}>--t-h2 · One day at a dusty site</p>
            <p className={g.h3}>--t-h3 · Sensor head</p>
            <p className={g.lg}>--t-lg · Lead paragraphs, 20 px</p>
            <p>--t-base · Body, 17 px, line height 1.55</p>
            <p className={g.sm}>--t-sm · Secondary, 15 px</p>
            <p className={g.xs}>--t-xs · Sources and captions, 13 px</p>
          </div>
          <p className={s.tableNote}>Everything at normal width. Headings weight 700 with tight tracking: −0.04em at h1, −0.03em at h2. Body weight 400. Variable font, self-hosted, font-display: swap, split into unicode-range subsets so only Latin loads for English pages.</p>
        </section>

        <section className={s.section} aria-labelledby="s-title">
          <h2 id="s-title" className={s.sectionHead}>Space, shape, motion</h2>
          <div className={g.scale}>
            {SPACE.map(([n, px], i) => (
              <div key={n} className={g.spaceRow}><code>--{n}</code><span className={`${g.bar} ${g[SPACE_CLASS[i]]}`} />{px}px</div>
            ))}
          </div>
          <ul className={s.list}>
            <li><b>Radius</b><span>--radius 3px on controls only. Sections are separated by 1–2px charcoal rules, not boxes.</span></li>
            <li><b>Shadow</b><span>None. Depth comes from rules and the one charcoal band.</span></li>
            <li><b>Touch</b><span>--tap 44px minimum height for every button, link in a menu, chip and field.</span></li>
            <li><b>Motion</b><span>--dur-1 150ms (hover), --dur-2 450ms (reveals), --dur-3 900ms (draw-ins, 3D fade). One curve, --ease. All motion stops with reduced motion; 3D falls back to its still.</span></li>
          </ul>
        </section>

        <section className={s.section} aria-labelledby="b-title">
          <h2 id="b-title" className={s.sectionHead}>Buttons</h2>
          <div className={g.states}>
            <div className={g.state}><button className="btn btn-primary">Plan a pilot</button>Default</div>
            <div className={g.state}><button className={`btn btn-primary ${g.forceHover}`}>Plan a pilot</button>Hover</div>
            <div className={g.state}><button className={`btn btn-primary ${g.forceFocus}`}>Plan a pilot</button>Focus (keyboard)</div>
            <div className={g.state}><button className={`btn btn-primary ${g.forceActive}`}>Plan a pilot</button>Active</div>
            <div className={g.state}><button className="btn btn-primary" disabled>Plan a pilot</button>Disabled</div>
            <div className={g.state}><button className="btn btn-primary" aria-busy="true">Sending request…</button>Loading</div>
          </div>
          <div className={`${g.states} ${s.sectionTight}`}>
            <div className={g.state}><button className="btn btn-quiet">Open the console</button>Default</div>
            <div className={g.state}><button className={`btn btn-quiet ${g.forceHover}`}>Open the console</button>Hover</div>
            <div className={g.state}><button className={`btn btn-quiet ${g.forceFocus}`}>Open the console</button>Focus</div>
            <div className={g.state}><button className={`btn btn-quiet ${g.forceActive}`}>Open the console</button>Active</div>
            <div className={g.state}><button className="btn btn-quiet" disabled>Open the console</button>Disabled</div>
            <div className={g.state}><button className="btn btn-quiet" aria-busy="true">Loading</button>Loading</div>
          </div>
          <div className={`${g.night} ${s.sectionTight} on-night`}>
            <div className={g.states}>
              <div className={g.state}><button className="btn btn-primary">Plan a pilot</button>Primary on night</div>
              <div className={g.state}><button className="btn btn-quiet">Open the demo console</button>Quiet on night</div>
            </div>
          </div>
        </section>

        <section className={s.section} aria-labelledby="f-title">
          <h2 id="f-title" className={s.sectionHead}>Fields</h2>
          <div className={s.formRow}>
            <div className={s.field}><label htmlFor="sg1">Default</label><input id="sg1" defaultValue="Aarohi Residency" /></div>
            <div className={s.field}><label htmlFor="sg2">Disabled</label><input id="sg2" defaultValue="Aarohi Residency" disabled /></div>
            <div className={s.field}>
              <label htmlFor="sg3">Error</label>
              <input id="sg3" defaultValue="name@" aria-invalid="true" aria-describedby="sg3-err" />
              <p id="sg3-err" className={s.err}>Enter an email address like name@company.in.</p>
            </div>
            <div className={s.field}><label htmlFor="sg4">With a hint</label><input id="sg4" aria-describedby="sg4-h" /><small id="sg4-h">Cities, system sizes, the problems you see most.</small></div>
          </div>
          <p className={s.formError} role="note">Form error: The request didn&rsquo;t reach us. Check your connection and send it again; what you typed is still here.</p>
          <div className={`${s.sent} ${s.sectionTight}`}><h3>Pilot request sent</h3><p>Success state: we&rsquo;ll reply by email within two working days.</p></div>
        </section>

        <section className={s.section} aria-labelledby="l-title">
          <h2 id="l-title" className={s.sectionHead}>Links and status tags</h2>
          <p><Link href="/how-it-works">A text link</Link> underlines thicker on hover and gets the amber focus ring.</p>
          <p className={s.sectionTight}><span className={s.status} data-s="Built">Built</span> <span className={s.status} data-s="Target">Target</span> <span className={s.estimate}>Our estimate</span> <span className="tag-sim">Demo data (simulated)</span></p>
        </section>
      </div>
    </>
  );
}
