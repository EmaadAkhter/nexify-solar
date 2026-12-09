import Link from "next/link";
import { redirect } from "next/navigation";
import { accountsEnabled, safeNext, signedIn } from "@/lib/access";
import { apiGet } from "@/lib/api";
import { SignupForm } from "@/components/console/AccountForms";
import { AuthFrame } from "@/components/console/AuthFrame";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Create an account" };

export default async function SignupPage({ searchParams }: { searchParams: Promise<{ next?: string; invite?: string }> }) {
  const sp = await searchParams;
  const next = safeNext(sp.next);
  if (!accountsEnabled()) redirect("/console/login");
  if (await signedIn()) redirect(sp.invite ? `/console/invite/${encodeURIComponent(sp.invite)}` : next);
  const inv = sp.invite ? await apiGet<{ org: string; role: string; email: string | null }>(`/v1/invites/${encodeURIComponent(sp.invite)}`).catch(() => null) : null;
  const loginHref = `/console/login${next !== "/console" ? `?next=${encodeURIComponent(next)}` : ""}`;
  return (
    <AuthFrame>
      <h1>{inv ? `Join ${inv.org} on Nexify` : "Create a Nexify account"}</h1>
      <p className={s.formLede}>
        {inv ? `You were invited as ${inv.role === "admin" || inv.role === "owner" ? "an" : "a"} ${inv.role}.`
          : "For installers and owners of solar sites. You get your own organisation: add your docks to it and invite your team."}
      </p>
      {sp.invite && !inv && <p className={s.formError} role="alert">That invitation has expired or was already used. You can still create an account with your own organisation.</p>}
      <SignupForm next={next} invite={inv ? sp.invite : undefined} inviteOrg={inv?.org} email={inv?.email ?? undefined} />
      <p className={s.formAlt}>Already have an account? <Link href={loginHref}>Sign in</Link>.</p>
    </AuthFrame>
  );
}
