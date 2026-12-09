"use server";
// Sign-up, sign-in, org switching and team management. Each action calls the
// backend with the person's own session, so the backend checks their role.
import { redirect } from "next/navigation";
import { revalidatePath } from "next/cache";
import { ApiError, apiPost, apiSend } from "@/lib/api";
import {
  accountsEnabled, caller, endSession, legacySignIn, passwordOk, pickOrg, safeNext, sessionToken, startSession, viewer,
} from "@/lib/access";

/** What a form gets back: errors per field (or "form"), and what was typed (never passwords). */
export interface FormState {
  errors?: Record<string, string>;
  values?: Record<string, string>;
  ok?: string;
  link?: string;
}

type Session = { token: string; orgs: { id: string }[] };

const str = (f: FormData, k: string) => String(f.get(k) ?? "").trim();

function fail(e: unknown, values: Record<string, string>, field = "form"): FormState {
  const msg = e instanceof ApiError ? e.message
    : e instanceof Error && e.name === "TimeoutError" ? "The server is waking up (it sleeps when idle). Try again in a minute."
    : "Could not reach the server. Try again in a minute.";
  // Put the message next to the field it is about.
  const lower = msg.toLowerCase();
  const at = lower.includes("password") ? "password" : lower.includes("email") ? "email"
    : lower.includes("organisation name") ? "orgName" : lower.includes("your name") ? "name" : field;
  return { errors: { [at]: msg }, values };
}

const EMAIL_RE = /^[^\s@<>]+@[^\s@<>]+\.[^\s@<>]+$/;

export async function login(_: FormState, f: FormData): Promise<FormState> {
  const next = safeNext(f.get("next"));
  if (!accountsEnabled()) {
    if (!passwordOk(str(f, "password"))) return { errors: { password: "That password is not right." } };
    await legacySignIn();
    redirect(next);
  }
  const values = { email: str(f, "email") };
  const errors: Record<string, string> = {};
  if (!EMAIL_RE.test(values.email)) errors.email = "Enter the email you signed up with.";
  if (!str(f, "password")) errors.password = "Enter your password.";
  if (Object.keys(errors).length) return { errors, values };
  let s: Session;
  try {
    s = await apiPost<Session>("/v1/auth/login", { email: values.email, password: String(f.get("password")) });
  } catch (e) {
    return fail(e, values, "password");
  }
  await startSession(s.token);
  redirect(next);
}

export async function signup(_: FormState, f: FormData): Promise<FormState> {
  const next = safeNext(f.get("next"));
  const invite = str(f, "invite");
  const values = { name: str(f, "name"), email: str(f, "email"), orgName: str(f, "orgName") };
  const pw = String(f.get("password") ?? "");
  const errors: Record<string, string> = {};
  if (!values.name) errors.name = "Enter your name.";
  if (!EMAIL_RE.test(values.email)) errors.email = "Enter a valid email address.";
  if (pw.length < 10) errors.password = "Use at least 10 characters.";
  if (!invite && !values.orgName) errors.orgName = "Name your company or team. You can rename it later.";
  if (Object.keys(errors).length) return { errors, values };
  let s: Session;
  try {
    s = await apiPost<Session>("/v1/auth/signup", { ...values, password: pw, invite: invite || undefined });
  } catch (e) {
    return fail(e, values);
  }
  await startSession(s.token, s.orgs[0]?.id);
  redirect(next);
}

export async function logout() {
  const token = await sessionToken();
  if (token) await apiPost("/v1/auth/logout", {}, { token }).catch(() => null);
  await endSession();
  redirect("/console");
}

export async function switchOrg(f: FormData) {
  const v = await viewer();
  const id = str(f, "org");
  if (v?.orgs.some((o) => o.id === id)) await pickOrg(id);
  redirect(safeNext(f.get("next")));
}

export async function acceptInvite(_: FormState, f: FormData): Promise<FormState> {
  const v = await viewer();
  if (!v) redirect(`/console/login?next=${encodeURIComponent(`/console/invite/${str(f, "code")}`)}`);
  let r: { orgId: string };
  try {
    r = await apiPost<{ orgId: string }>(`/v1/invites/${encodeURIComponent(str(f, "code"))}/accept`, {}, { token: v.token });
  } catch (e) {
    return fail(e, {});
  }
  await pickOrg(r.orgId);
  redirect("/console");
}

export async function createOrg(_: FormState, f: FormData): Promise<FormState> {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/team");
  const values = { orgName: str(f, "orgName") };
  if (!values.orgName) return { errors: { orgName: "Name the organisation." }, values };
  let r: { id: string };
  try {
    r = await apiPost<{ id: string }>("/v1/orgs", { name: values.orgName }, { token: v.token });
  } catch (e) {
    return fail(e, values, "orgName");
  }
  await pickOrg(r.id);
  redirect("/console/team");
}

/**
 * The founding team: whoever knows CONSOLE_PASSWORD joins the org of the
 * server's own token (the one that holds the demo sites and the first docks)
 * as an owner. The server makes a one-time invite and accepts it for them.
 */
export async function joinTeam(_: FormState, f: FormData): Promise<FormState> {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/team");
  if (!passwordOk(String(f.get("password") ?? ""))) return { errors: { password: "That is not the team password." } };
  try {
    const inv = await apiPost<{ code: string }>("/v1/org/invites", { role: "owner" });
    const r = await apiPost<{ orgId: string }>(`/v1/invites/${inv.code}/accept`, {}, { token: v.token });
    await pickOrg(r.orgId);
  } catch (e) {
    return fail(e, {});
  }
  redirect("/console/team");
}

// ---- managing the current org ----------------------------------------------------

async function who() {
  const c = await caller();
  if (!c) redirect("/console/login?next=/console/team");
  return c;
}

export async function invite(_: FormState, f: FormData): Promise<FormState> {
  const c = await who();
  const values = { role: str(f, "role") || "operator", email: str(f, "email") };
  if (values.email && !EMAIL_RE.test(values.email)) return { errors: { email: "Enter a valid email, or leave it empty." }, values };
  try {
    const r = await apiPost<{ url: string }>("/v1/org/invites", { role: values.role, email: values.email || undefined }, c);
    revalidatePath("/console/team");
    return { ok: "Invitation ready. Send this link to them; it works once, for 7 days.", link: r.url, values: { role: values.role } };
  } catch (e) {
    return fail(e, values);
  }
}

export async function revokeInvite(_: FormState, f: FormData): Promise<FormState> {
  const c = await who();
  try {
    await apiSend("DELETE", `/v1/org/invites/${encodeURIComponent(str(f, "id"))}`, undefined, c);
  } catch (e) {
    return fail(e, {});
  }
  revalidatePath("/console/team");
  return { ok: "Revoked." };
}

export async function changeRole(_: FormState, f: FormData): Promise<FormState> {
  const c = await who();
  const values = { role: str(f, "role") };
  try {
    await apiSend("PATCH", `/v1/org/members/${encodeURIComponent(str(f, "id"))}`, { role: values.role }, c);
  } catch (e) {
    return fail(e, values);
  }
  revalidatePath("/console", "layout");
  return { ok: "Saved.", values };
}

export async function removeMember(_: FormState, f: FormData): Promise<FormState> {
  const c = await who();
  const leaving = f.get("self") === "1";
  try {
    await apiSend("DELETE", `/v1/org/members/${encodeURIComponent(str(f, "id"))}`, undefined, c);
  } catch (e) {
    return fail(e, {});
  }
  if (leaving) redirect("/console");
  revalidatePath("/console/team");
  return { ok: "Removed." };
}

export async function renameOrg(_: FormState, f: FormData): Promise<FormState> {
  const c = await who();
  const values = { orgName: str(f, "orgName") };
  try {
    await apiSend("PATCH", "/v1/org", { name: values.orgName }, c);
  } catch (e) {
    return fail(e, values, "orgName");
  }
  revalidatePath("/console", "layout");
  return { ok: "Renamed.", values };
}

export async function updateAccount(_: FormState, f: FormData): Promise<FormState> {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/account");
  const values = { name: str(f, "name") };
  const pw = String(f.get("password") ?? "");
  const body: Record<string, string> = {};
  if (values.name && values.name !== v.user.name) body.name = values.name;
  if (pw) {
    if (pw.length < 10) return { errors: { password: "Use at least 10 characters." }, values };
    body.password = pw;
    body.currentPassword = String(f.get("currentPassword") ?? "");
  }
  if (!Object.keys(body).length) return { ok: "Nothing to change.", values };
  try {
    await apiSend("PATCH", "/v1/me", body, { token: v.token });
  } catch (e) {
    const r = fail(e, values);
    if (r.errors?.password?.includes("current")) return { errors: { currentPassword: r.errors.password }, values };
    return r;
  }
  revalidatePath("/console", "layout");
  return { ok: pw ? "Saved. Other browsers signed in to this account are now signed out." : "Saved.", values };
}
