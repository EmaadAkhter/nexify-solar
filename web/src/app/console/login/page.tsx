import { redirect } from "next/navigation";
import { gateEnabled, passwordOk, signIn } from "@/lib/access";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";

async function login(form: FormData) {
  "use server";
  const next = String(form.get("next") ?? "/console");
  if (!passwordOk(String(form.get("password") ?? ""))) redirect(`/console/login?error=1&next=${encodeURIComponent(next)}`);
  await signIn();
  redirect(next.startsWith("/console") ? next : "/console");
}

export default async function LoginPage({ searchParams }: { searchParams: Promise<{ next?: string; error?: string }> }) {
  const { next = "/console", error } = await searchParams;
  if (!gateEnabled()) redirect(next);
  return (
    <div className={s.formPage}>
      <h1>Sign in to the live console</h1>
      <p className={s.formLede}>Demo sites are open to everyone. Live sites and adding devices need the console password.</p>
      <form action={login} className={s.form}>
        <input type="hidden" name="next" value={next} />
        <label className={s.field}>
          <span>Password</span>
          <input type="password" name="password" autoComplete="current-password" required autoFocus />
        </label>
        {error && <p className={s.formError} role="alert">That password is not right.</p>}
        <button type="submit" className={s.primaryBtn}>Sign in</button>
      </form>
    </div>
  );
}
