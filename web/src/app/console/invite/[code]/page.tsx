import Link from "next/link";
import { redirect } from "next/navigation";
import { accountsEnabled, viewer } from "@/lib/access";
import { apiGet } from "@/lib/api";
import { AcceptInvite } from "@/components/console/AccountForms";
import { AuthFrame } from "@/components/console/AuthFrame";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Invitation" };

export default async function InvitePage({ params }: { params: Promise<{ code: string }> }) {
  const { code } = await params;
  if (!accountsEnabled()) redirect("/console");
  const inv = await apiGet<{ org: string; orgId: string; role: string; invitedBy: string | null; expiresAt: number }>(`/v1/invites/${encodeURIComponent(code)}`).catch(() => null);
  if (!inv) {
    return (
      <AuthFrame>
        <h1>This invitation no longer works</h1>
        <p className={s.formLede}>It has expired, was revoked, or was already used. Ask the person who sent it for a new link.</p>
        <p className={s.formAlt}><Link href="/console">Go to the console</Link></p>
      </AuthFrame>
    );
  }
  const v = await viewer();
  const member = v?.orgs.some((o) => o.id === inv.orgId);
  const here = `/console/invite/${encodeURIComponent(code)}`;
  return (
    <AuthFrame>
      <h1>Join {inv.org}</h1>
      <p className={s.formLede}>
        {inv.invitedBy ? `${inv.invitedBy} invited you` : "You are invited"} as {inv.role === "admin" || inv.role === "owner" ? "an" : "a"} <b>{inv.role}</b>.
        {" "}The link works once and ends {new Intl.DateTimeFormat("en-IN", { day: "numeric", month: "short" }).format(new Date(inv.expiresAt))}.
      </p>
      {member ? <p className={s.formAlt}>You are already in {inv.org}. <Link href="/console">Open the console</Link>.</p>
        : v ? <AcceptInvite code={code} org={inv.org} /> : (
          <div className={s.form}>
            <Link className={`${s.primaryBtn} ${s.authBtn}`} href={`/console/signup?invite=${encodeURIComponent(code)}`}>Create an account and join</Link>
            <p className={s.formAlt}>Have an account? <Link href={`/console/login?next=${encodeURIComponent(here)}`}>Sign in to accept</Link>.</p>
          </div>
        )}
    </AuthFrame>
  );
}
