// Development only: renders one 3D scene full-window so scripts/posters.mjs
// can screenshot it into the poster images. 404 in production.
import { notFound } from "next/navigation";
import { RenderClient } from "./RenderClient";

export default async function Render({ searchParams }: { searchParams: Promise<Record<string, string>> }) {
  if (process.env.NODE_ENV !== "development") notFound();
  const q = await searchParams;
  return <RenderClient v={q.v ?? "hero"} p={Number(q.p ?? 0.56)} explode={q.explode === "1"} />;
}
