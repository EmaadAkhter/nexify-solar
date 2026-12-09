import { redirect } from "next/navigation";
import { apiConfigured, apiGet } from "@/lib/api";
import { atLeast, caller, currentRole, viewer } from "@/lib/access";
import { FirmwarePanel, type FirmwareData } from "@/components/console/FirmwarePanel";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Firmware" };

export default async function FirmwarePage() {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/firmware");
  const c = await caller();
  const data = apiConfigured() && c ? await apiGet<FirmwareData>("/v1/firmware", c).catch(() => null) : null;
  const admin = atLeast(await currentRole(), "admin");

  return (
    <div className={s.formPage} style={{ maxWidth: 980 }}>
      <h1>Dock firmware</h1>
      <p className={s.formLede}>
        Update docks over Wi-Fi. A dock downloads the build when its robot is parked, checks it, restarts on it,
        and goes back to its old build by itself if the new one can&apos;t reach the cloud.
      </p>
      {data ? <FirmwarePanel initial={data} admin={admin} />
        : <p className={s.editErr} role="alert">The firmware list could not be loaded. The backend may be waking up: reload in a minute.</p>}
    </div>
  );
}
