import { getFleet, liveConfigured } from "@/lib/data";
import { signedIn } from "@/lib/access";
import { FleetList } from "@/components/console/FleetList";
import { inr } from "@/lib/format";
import { needsAttention } from "@/lib/verdicts";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";

export default async function FleetPage() {
  const sites = await getFleet({ live: await signedIn() });
  const attention = sites.filter((x) => needsAttention(x.verdict));
  const lost = attention.reduce((a, x) => a + x.inrLostPerDay, 0);
  const dust = sites.filter((x) => x.verdict === "dust").length;
  const visits = sites.filter((x) => x.action === "call_installer" || x.action === "check_shade").length;
  return (
    <>
      <div className={s.fleetHead}>
        <div>
          <h1>{attention.length ? `${attention.length} of ${sites.length} sites need something today` : `All ${sites.length} sites are fine`}</h1>
          <p className={s.fleetSum}>
            Faults are costing {inr(lost)} a day across the fleet. {dust ? `${dust} dusty site${dust > 1 ? "s" : ""} will be cleaned by the robot at dusk, ` : ""}
            {visits ? `${visits} need${visits === 1 ? "s" : ""} a person: a technician visit or a look for new shade.` : "No site needs a visit."}
          </p>
        </div>
        <span className="tag-sim">{liveConfigured() ? "Live devices first, then demo sites (simulated)" : "Demo data (simulated)"}</span>
      </div>
      <FleetList sites={sites} />
    </>
  );
}
