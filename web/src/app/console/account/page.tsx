import { redirect } from "next/navigation";
import { viewer } from "@/lib/access";
import { AccountForm } from "@/components/console/AccountForms";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Your account" };

export default async function AccountPage() {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/account");
  return (
    <div className={s.formPage}>
      <p className={s.eyebrow}>Account</p>
      <h1>{v.user.name}</h1>
      <p className={s.formLede}>{v.user.email}</p>
      <div className={s.pageCard}><AccountForm name={v.user.name} email={v.user.email} /></div>
    </div>
  );
}
