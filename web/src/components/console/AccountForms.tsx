"use client";
// Forms for signing in, signing up and managing an org. Each one posts to a
// server action, shows errors next to the field, and keeps what was typed.
import { useActionState, useId, useRef } from "react";
import {
  acceptInvite, changeRole, createOrg, invite, joinTeam, login, removeMember, renameOrg, revokeInvite, signup, switchOrg,
  updateAccount, type FormState,
} from "@/app/console/_actions/auth";
import s from "./console.module.css";

const init: FormState = {};

function Field({ label, name, state, help, ...input }: {
  label: string; name: string; state: FormState; help?: string;
} & React.InputHTMLAttributes<HTMLInputElement>) {
  const id = useId();
  const err = state.errors?.[name];
  const describedBy = [help && `${id}-h`, err && `${id}-e`].filter(Boolean).join(" ") || undefined;
  return (
    <label className={s.field} htmlFor={id}>
      <span>{label}</span>
      <input id={id} name={name} defaultValue={input.type === "password" ? undefined : state.values?.[name] ?? (input.defaultValue as string | undefined)}
        aria-invalid={err ? true : undefined} aria-describedby={describedBy} {...input} key={input.type === "password" ? undefined : state.values?.[name]} />
      {help && <small id={`${id}-h`}>{help}</small>}
      {err && <span className={s.fieldError} id={`${id}-e`} role="alert">{err}</span>}
    </label>
  );
}

function FormError({ state }: { state: FormState }) {
  return state.errors?.form ? <p className={s.formError} role="alert">{state.errors.form}</p> : null;
}

function Submit({ pending, idle, busy, className = s.primaryBtn }: { pending: boolean; idle: string; busy: string; className?: string }) {
  return <button type="submit" className={`${className} ${s.authBtn}`} disabled={pending} aria-busy={pending || undefined}>{pending ? busy : idle}</button>;
}

export function LoginForm({ next, legacy }: { next: string; legacy: boolean }) {
  const [state, action, pending] = useActionState(login, init);
  return (
    <form action={action} className={s.form} noValidate>
      <input type="hidden" name="next" value={next} />
      {!legacy && <Field label="Email" name="email" type="email" autoComplete="email" required autoFocus state={state} />}
      <Field label="Password" name="password" type="password" autoComplete="current-password" required autoFocus={legacy} state={state} />
      <FormError state={state} />
      <Submit pending={pending} idle="Sign in" busy="Signing in…" />
    </form>
  );
}

export function SignupForm({ next, invite: code, inviteOrg, email }: { next: string; invite?: string; inviteOrg?: string; email?: string }) {
  const [state, action, pending] = useActionState(signup, init);
  return (
    <form action={action} className={s.form} noValidate>
      <input type="hidden" name="next" value={next} />
      {code && <input type="hidden" name="invite" value={code} />}
      <Field label="Your name" name="name" autoComplete="name" required maxLength={60} autoFocus state={state} />
      <Field label="Email" name="email" type="email" autoComplete="email" required defaultValue={email} state={state} />
      <Field label="Password" name="password" type="password" autoComplete="new-password" required minLength={10} help="At least 10 characters." state={state} />
      {code ? <p className={s.muted}>You will join <b>{inviteOrg}</b>.</p> :
        <Field label="Company or team name" name="orgName" autoComplete="organization" required maxLength={80}
          help="Your docks and sites belong to it. You can invite people to it later." state={state} />}
      <FormError state={state} />
      <Submit pending={pending} idle="Create account" busy="Creating…" />
    </form>
  );
}

export function AcceptInvite({ code, org }: { code: string; org: string }) {
  const [state, action, pending] = useActionState(acceptInvite, init);
  return (
    <form action={action} className={s.form}>
      <input type="hidden" name="code" value={code} />
      <FormError state={state} />
      <Submit pending={pending} idle={`Join ${org}`} busy="Joining…" />
    </form>
  );
}

export function OrgSwitcher({ orgs, current, next }: { orgs: { id: string; name: string }[]; current: string; next: string }) {
  const ref = useRef<HTMLFormElement>(null);
  return (
    <form action={switchOrg} ref={ref} className={s.orgSwitch}>
      <input type="hidden" name="next" value={next} />
      <label className={s.srOnly} htmlFor="org-switch">Organisation</label>
      <select id="org-switch" name="org" defaultValue={current} onChange={() => ref.current?.requestSubmit()}>
        {orgs.map((o) => <option key={o.id} value={o.id}>{o.name}</option>)}
      </select>
      <noscript><button type="submit" className={s.ghostBtn}>Switch</button></noscript>
    </form>
  );
}

export function CreateOrgForm() {
  const [state, action, pending] = useActionState(createOrg, init);
  return (
    <form action={action} className={s.form} noValidate>
      <Field label="Organisation name" name="orgName" required maxLength={80} state={state} />
      <FormError state={state} />
      <Submit pending={pending} idle="Create organisation" busy="Creating…" />
    </form>
  );
}

export function JoinTeamForm() {
  const [state, action, pending] = useActionState(joinTeam, init);
  return (
    <form action={action} className={s.form} noValidate>
      <Field label="Team password" name="password" type="password" autoComplete="off" required state={state}
        help="The console password from before accounts existed (CONSOLE_PASSWORD)." />
      <FormError state={state} />
      <Submit pending={pending} idle="Join as owner" busy="Joining…" className={s.ghostBtn} />
    </form>
  );
}

const ROLES: { id: string; label: string }[] = [
  { id: "viewer", label: "Viewer" }, { id: "operator", label: "Operator" }, { id: "admin", label: "Admin" }, { id: "owner", label: "Owner" },
];

export function InviteForm({ canOwner }: { canOwner: boolean }) {
  const [state, action, pending] = useActionState(invite, init);
  const roles = ROLES.filter((r) => canOwner || r.id !== "owner");
  return (
    <form action={action} className={s.form} noValidate>
      <div className={s.fieldGrid}>
        <Field label="Their email (optional)" name="email" type="email" autoComplete="off" state={state} help="Only shown on the invitation, as a reminder." />
        <label className={s.field}>
          <span>Role</span>
          <select name="role" defaultValue={state.values?.role ?? "operator"} key={state.values?.role}>
            {roles.map((r) => <option key={r.id} value={r.id}>{r.label}</option>)}
          </select>
        </label>
      </div>
      <FormError state={state} />
      {state.link && (
        <div role="status">
          <p className={s.okNote}>{state.ok}</p>
          <div className={s.linkBox}>
            <input readOnly value={state.link} aria-label="Invitation link" onFocus={(e) => e.currentTarget.select()} />
            <button type="button" className={s.ghostBtn} onClick={() => navigator.clipboard?.writeText(state.link ?? "")}>Copy link</button>
          </div>
        </div>
      )}
      <Submit pending={pending} idle="Create invitation link" busy="Creating…" />
    </form>
  );
}

export function RevokeInvite({ id }: { id: string }) {
  const [state, action, pending] = useActionState(revokeInvite, init);
  return (
    <form action={action} className={s.memberActions}>
      <input type="hidden" name="id" value={id} />
      {state.errors?.form && <span className={s.fieldError} role="alert">{state.errors.form}</span>}
      <button type="submit" className={s.ghostBtn} disabled={pending}>{pending ? "Revoking…" : "Revoke"}</button>
    </form>
  );
}

export function MemberControls({ id, role, self, canOwner }: { id: string; role: string; self: boolean; canOwner: boolean }) {
  const [rs, roleAction, rolePending] = useActionState(changeRole, init);
  const [ds, delAction, delPending] = useActionState(removeMember, init);
  const sel = useId();
  const options = ROLES.filter((r) => canOwner || r.id === "viewer" || r.id === "operator");
  const err = rs.errors?.form ?? rs.errors?.role ?? ds.errors?.form;
  return (
    <div className={s.memberActions}>
      <form action={roleAction} className={s.memberActions}>
        <input type="hidden" name="id" value={id} />
        <label className={s.srOnly} htmlFor={sel}>Role</label>
        <select id={sel} name="role" defaultValue={rs.values?.role ?? role}>
          {options.map((r) => <option key={r.id} value={r.id}>{r.label}</option>)}
        </select>
        <button type="submit" className={s.ghostBtn} disabled={rolePending}>{rolePending ? "Saving…" : "Save role"}</button>
      </form>
      <form action={delAction}>
        <input type="hidden" name="id" value={id} />
        {self && <input type="hidden" name="self" value="1" />}
        <button type="submit" className={s.dangerBtn} disabled={delPending}>{delPending ? "…" : self ? "Leave" : "Remove"}</button>
      </form>
      {rs.ok && !err && <span className={s.okNote} role="status">{rs.ok}</span>}
      {err && <span className={s.fieldError} role="alert">{err}</span>}
    </div>
  );
}

export function LeaveOrg({ id }: { id: string }) {
  const [state, action, pending] = useActionState(removeMember, init);
  return (
    <form action={action} className={s.memberActions}>
      <input type="hidden" name="id" value={id} />
      <input type="hidden" name="self" value="1" />
      <button type="submit" className={s.ghostBtn} disabled={pending}>{pending ? "Leaving…" : "Leave"}</button>
      {state.errors?.form && <span className={s.fieldError} role="alert">{state.errors.form}</span>}
    </form>
  );
}

export function RenameOrgForm({ name }: { name: string }) {
  const [state, action, pending] = useActionState(renameOrg, init);
  return (
    <form action={action} className={s.form} noValidate>
      <Field label="Organisation name" name="orgName" defaultValue={name} required maxLength={80} state={state} />
      <FormError state={state} />
      {state.ok && <p className={s.okNote} role="status">{state.ok}</p>}
      <Submit pending={pending} idle="Rename" busy="Saving…" className={s.ghostBtn} />
    </form>
  );
}

export function AccountForm({ name, email }: { name: string; email: string }) {
  const [state, action, pending] = useActionState(updateAccount, init);
  return (
    <form action={action} className={s.form} noValidate>
      <Field label="Your name" name="name" defaultValue={name} required maxLength={60} autoComplete="name" state={state}
        help="Shown on case notes, acknowledgements and clean commands." />
      <p className={s.muted}>Email: {email}</p>
      <div className={s.fieldGrid}>
        <Field label="Current password" name="currentPassword" type="password" autoComplete="current-password" state={state} />
        <Field label="New password" name="password" type="password" autoComplete="new-password" minLength={10} state={state}
          help="Leave empty to keep it." />
      </div>
      <FormError state={state} />
      {state.ok && <p className={s.okNote} role="status">{state.ok}</p>}
      <Submit pending={pending} idle="Save" busy="Saving…" />
    </form>
  );
}

