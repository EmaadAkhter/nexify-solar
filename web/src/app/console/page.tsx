import Link from "next/link";
import { fleetSource, getFleet } from "@/lib/data";
import { accountsEnabled, atLeast, caller, signedIn, viewer } from "@/lib/access";
import { FleetView } from "@/components/console/FleetView";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";

export default async function FleetPage() {
  const v = await viewer();
  const sites = await getFleet({ live: await signedIn(), who: await caller() });
  const own = sites.filter((x) => x.own).length;
  return (
    <>
      {accountsEnabled() && !v && (
        <p className={s.notice}>These are simulated demo sites. <Link href="/console/signup">Create an account</Link> to add your own docks, or <Link href="/console/login">sign in</Link>.</p>
      )}
      {v && !v.org && <p className={s.notice}>You are not in an organisation yet. <Link href="/console/team">Create one or join with an invitation</Link>.</p>}
      {v?.org && own === 0 && (
        <p className={s.notice}>
          {v.org.name} has no docks yet.{" "}
          {atLeast(v.org.role, "admin") ? <><Link href="/console/add">Add your first dock</Link> with the code on its control box.</> : "Ask an admin to add one."}
          {" "}The sites below are simulated demos.
        </p>
      )}
      <span className="tag-sim" style={{ float: "right", marginTop: 8 }}>{fleetSource(sites)}</span>
      <FleetView sites={sites} />
    </>
  );
}
