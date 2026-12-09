import { Footer, Header } from "@/components/site/Chrome";

export default function SiteLayout({ children }: { children: React.ReactNode }) {
  return (
    <>
      <a href="#main" className="skip">Skip to content</a>
      <Header />
      <main id="main" tabIndex={-1} className="site-main">{children}</main>
      <Footer />
    </>
  );
}
