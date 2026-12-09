import Link from "next/link";
import { redirect } from "next/navigation";
import { apiConfigured } from "@/lib/api";
import { accountsEnabled, atLeast, caller, currentRole, signedIn, viewer } from "@/lib/access";
import { getFleet } from "@/lib/data";
import { AddDevice } from "@/components/console/AddDevice";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Add device" };

export default async function AddPage({ searchParams }: { searchParams: Promise<{ code?: string }> }) {
  const { code = "" } = await searchParams;
  const here = `/console/add${code ? `?code=${encodeURIComponent(code)}` : ""}`;
  // A QR scan from the control box lands here: sign in or sign up first, then come back with the code.
  if (!(await signedIn())) redirect(`/console/${accountsEnabled() ? "signup" : "login"}?next=${encodeURIComponent(here)}`);
  const v = await viewer();
  const role = await currentRole();
  const who = await caller();
  const sites = apiConfigured() ? (await getFleet({ who })).filter((x) => (accountsEnabled() ? x.own : x.live)).map((x) => ({ id: x.id, name: `${x.name}${x.city ? `, ${x.city}` : ""}` })) : [];
  return (
    <div className={s.formPage}>
      <p className={s.eyebrow}>Add device</p>
      <h1>Add a dock{v?.org ? ` to ${v.org.name}` : ""}</h1>
      <p className={s.formLede}>
        On the control box, open <b>Setup</b> and tap <b>Add to web</b>. Scan the QR code it shows, or type the 8-character code here.
        {v && v.orgs.length > 1 && " To add it to a different organisation, switch at the top first."}
      </p>
      {!apiConfigured() ? <p className={s.formError}>The live backend is not configured. Set NEXIFY_API_URL and NEXIFY_API_TOKEN (see web/README.md).</p>
        : accountsEnabled() && !v?.org ? <p className={s.notice}>You need an organisation to add a dock to. <Link href="/console/team">Create one</Link>, then scan the code again.</p>
        : !atLeast(role, "admin") ? <p className={s.notice}>Adding docks needs the admin role in {v?.org?.name ?? "this organisation"}. Ask an owner or admin on the <Link href="/console/team">Team page</Link>.</p>
        : <div className={s.pageCard}><AddDevice initialCode={code} sites={sites} /></div>}
    </div>
  );
}
