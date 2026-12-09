import { fleetSource, getFleet } from "@/lib/data";
import { signedIn } from "@/lib/access";
import { FleetView } from "@/components/console/FleetView";

export const dynamic = "force-dynamic";

export default async function FleetPage() {
  const sites = await getFleet({ live: await signedIn() });
  return (
    <>
      <span className="tag-sim" style={{ float: "right", marginTop: 8 }}>{fleetSource(sites)}</span>
      <FleetView sites={sites} />
    </>
  );
}
