import Link from "next/link";
import { redirect } from "next/navigation";
import { accountsEnabled, gateEnabled, safeNext, signedIn } from "@/lib/access";
import { LoginForm } from "@/components/console/AccountForms";
import { AuthFrame } from "@/components/console/AuthFrame";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Sign in" };

export default async function LoginPage({ searchParams }: { searchParams: Promise<{ next?: string }> }) {
  const next = safeNext((await searchParams).next);
  const accounts = accountsEnabled();
  if (!accounts && !gateEnabled()) redirect(next);
  if (accounts && (await signedIn())) redirect(next);
  return (
    <AuthFrame>
      <h1>Sign in to the Nexify console</h1>
      <p className={s.formLede}>
        {accounts ? "See your organisation's sites and docks, add a dock, and invite your team. Demo sites stay open without an account."
          : "Demo sites are open to everyone. Live sites and adding devices need the console password."}
      </p>
      <LoginForm next={next} legacy={!accounts} />
      {accounts && (
        <p className={s.formAlt}>
          New here? <Link href={`/console/signup${next !== "/console" ? `?next=${encodeURIComponent(next)}` : ""}`}>Create an account</Link>.
          {" "}Forgot your password? There is no email reset yet: ask an admin of your organisation for a new invitation.
        </p>
      )}
    </AuthFrame>
  );
}
