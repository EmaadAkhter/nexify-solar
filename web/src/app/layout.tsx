import type { Metadata, Viewport } from "next";
import { connection } from "next/server";
import { SITE_URL } from "@/lib/site";
import "./globals.css";

export const metadata: Metadata = {
  metadataBase: new URL(SITE_URL),
  title: { default: "Nexify: know why your solar output dropped", template: "%s · Nexify" },
  description:
    "Nexify tells rooftop solar installers why a system lost output (dust, shade, wiring or cloud) and cleans the panels itself when dust is the cause.",
  applicationName: "Nexify",
  openGraph: {
    type: "website",
    siteName: "Nexify",
    locale: "en_IN",
    images: [{ url: "/media/og.jpg", width: 1200, height: 630, alt: "The Nexify dock cleaning a row of rooftop solar panels at sunset." }],
  },
  twitter: { card: "summary_large_image", images: ["/media/og.jpg"] },
  icons: { icon: "/icon.svg" },
};

export const viewport: Viewport = { themeColor: "#0b1531" };

export default async function RootLayout({ children }: { children: React.ReactNode }) {
  // Every page renders per request so it can carry the CSP nonce set in proxy.ts.
  await connection();
  return (
    <html lang="en-IN">
      <body>{children}</body>
    </html>
  );
}
