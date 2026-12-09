import { redirect } from "next/navigation";
import { apiConfigured, apiGet } from "@/lib/api";
import { caller, viewer } from "@/lib/access";
import { AlertsPanel, type AlertsData } from "@/components/console/AlertsPanel";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Alerts" };

export default async function AlertsPage() {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/alerts");
  const c = await caller();
  const data = apiConfigured() && c ? await apiGet<AlertsData>("/v1/org/alerts", c).catch(() => null) : null;

  return (
    <div className={s.formPage} style={{ maxWidth: 980 }}>
      <h1>Alerts</h1>
      <p className={s.formLede}>
        Get a message when a site needs a person: a wiring fault, new shade, a faulty reference cell, a stopped robot,
        or a clean that did not bring the output back. Dust is left to the robot, so it never sends an alert.
      </p>
      {data ? <AlertsPanel initial={data} />
        : <p className={s.editErr} role="alert">Alert settings could not be loaded. The backend may be waking up: reload in a minute.</p>}
    </div>
  );
}
