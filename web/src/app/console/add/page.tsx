import { redirect } from "next/navigation";
import { apiConfigured } from "@/lib/api";
import { signedIn } from "@/lib/access";
import { getFleet } from "@/lib/data";
import { AddDevice } from "@/components/console/AddDevice";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Add device" };

export default async function AddPage({ searchParams }: { searchParams: Promise<{ code?: string }> }) {
  const { code = "" } = await searchParams;
  if (!(await signedIn())) redirect(`/console/login?next=${encodeURIComponent(`/console/add${code ? `?code=${code}` : ""}`)}`);
  const sites = apiConfigured() ? (await getFleet()).filter((x) => x.live).map((x) => ({ id: x.id, name: `${x.name}${x.city ? `, ${x.city}` : ""}` })) : [];
  return (
    <div className={s.formPage}>
      <h1>Add a dock</h1>
      <p className={s.formLede}>
        On the control box, open <b>Setup</b> and tap <b>Add to web</b>. Scan the QR code it shows, or type the 8-character code here.
      </p>
      {apiConfigured() ? <AddDevice initialCode={code} sites={sites} /> :
        <p className={s.formError}>The live backend is not configured. Set NEXIFY_API_URL and NEXIFY_API_TOKEN (see web/README.md).</p>}
    </div>
  );
}
