import type { Metadata } from "next";
import "./globals.css";

export const metadata: Metadata = {
  title: { default: "Nexify: know why your solar output dropped", template: "%s · Nexify" },
  description:
    "Nexify tells installers and owners why a rooftop solar system lost output (dust, shade, wiring or cloud) and cleans the panels itself when dust is the cause.",
};

export default function RootLayout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="en-IN">
      <body>{children}</body>
    </html>
  );
}
