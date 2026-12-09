import type { Metadata } from "next";
import Link from "next/link";
import { Footer, Header } from "@/components/site/Chrome";

export const metadata: Metadata = { title: "Page not found", robots: { index: false } };

export default function NotFound() {
  return (
    <>
      <Header />
      <main id="main" className="site-main">
        <section className="wrap not-found" aria-labelledby="nf-title">
          <p className="not-found-code">404</p>
          <h1 id="nf-title">This page isn&rsquo;t on the roof.</h1>
          <p className="not-found-lead">The link may be old, or the address has a typo. These are the places most people look for:</p>
          <div className="not-found-links">
            <Link href="/" className="btn btn-primary">Home</Link>
            <Link href="/how-it-works" className="btn btn-quiet">How it works</Link>
            <Link href="/console" className="btn btn-quiet">Demo console</Link>
          </div>
        </section>
      </main>
      <Footer />
    </>
  );
}
