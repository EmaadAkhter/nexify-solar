import { redirect } from "next/navigation";
import { apiGet } from "@/lib/api";
import { atLeast, caller, teamPasswordSet, viewer, type Role } from "@/lib/access";
import {
  CreateOrgForm, InviteForm, JoinTeamForm, LeaveOrg, MemberControls, RenameOrgForm, RevokeInvite,
} from "@/components/console/AccountForms";
import s from "@/components/console/console.module.css";

export const dynamic = "force-dynamic";
export const metadata = { title: "Team" };

interface Org {
  id: string; name: string; role: Role; me: string | null;
  members: { id: string; email: string; name: string; role: Role; since: number }[];
  invites: { id: string; role: Role; email: string | null; by: string | null; expiresAt: number }[];
}

const date = (ms: number) => new Intl.DateTimeFormat("en-IN", { day: "numeric", month: "short" }).format(new Date(ms));

export default async function TeamPage() {
  const v = await viewer();
  if (!v) redirect("/console/login?next=/console/team");
  const c = await caller();
  const org = c ? await apiGet<Org>("/v1/org", c).catch(() => null) : null;
  const admin = atLeast(org?.role, "admin");
  const owner = atLeast(org?.role, "owner");

  return (
    <div className={s.formPage} style={{ maxWidth: 820 }}>
      <p className={s.eyebrow}>Team</p>
      <h1>{org ? org.name : "Your team"}</h1>
      <p className={s.formLede}>
        {org ? `You are ${org.role === "admin" || org.role === "owner" ? "an" : "a"} ${org.role} here. Everyone below sees this organisation's sites and docks.`
          : "You are not in an organisation. Create one, or ask someone to send you an invitation link."}
      </p>

      <div className={s.teamGrid}>
        {org && (
          <section className={s.teamSection} aria-labelledby="members-h">
            <h2 id="members-h">Members</h2>
            <ul className={s.memberList}>
              {org.members.map((m) => {
                const self = m.id === org.me;
                // Admins manage operators and viewers; owners manage everyone.
                const manage = !self && (owner || (admin && !atLeast(m.role, "admin")));
                return (
                  <li key={m.id} className={s.memberRow}>
                    <div className={s.memberWho}>
                      <b>{m.name}{self ? " (you)" : ""}</b>
                      <span>{m.email}, joined {date(m.since)}</span>
                    </div>
                    {manage ? <MemberControls id={m.id} role={m.role} self={false} canOwner={owner} />
                      : <div className={s.memberActions}><span className={s.roleTag} data-role={m.role}>{m.role}</span>{self && <LeaveOrg id={m.id} />}</div>}
                  </li>
                );
              })}
            </ul>
            <ul className={s.roleHelp}>
              <li><b>Viewer</b> sees sites, docks and case files.</li>
              <li><b>Operator</b> also sends Clean now and Stop, and acknowledges and notes cases.</li>
              <li><b>Admin</b> also adds and removes docks, edits sites and invites people.</li>
              <li><b>Owner</b> also manages admins and owners, and renames the organisation.</li>
            </ul>
          </section>
        )}

        {org && admin && (
          <section className={s.teamSection} aria-labelledby="invite-h">
            <h2 id="invite-h">Invite someone</h2>
            <p>Make a link and send it however you like. Whoever opens it creates an account, or signs in, and joins with the role you pick.</p>
            <InviteForm canOwner={owner} />
            {org.invites.length > 0 && (
              <>
                <h3 style={{ marginTop: 22, fontSize: 16 }}>Open invitations</h3>
                <ul className={s.memberList}>
                  {org.invites.map((i) => (
                    <li key={i.id} className={s.memberRow}>
                      <div className={s.memberWho}>
                        <b>{i.email ?? "Anyone with the link"}</b>
                        <span>{i.role}, made by {i.by ?? "someone"}, ends {date(i.expiresAt)}</span>
                      </div>
                      <RevokeInvite id={i.id} />
                    </li>
                  ))}
                </ul>
              </>
            )}
          </section>
        )}

        {org && owner && (
          <section className={s.teamSection} aria-labelledby="rename-h">
            <h2 id="rename-h">Organisation name</h2>
            <RenameOrgForm name={org.name} />
          </section>
        )}

        <section className={s.teamSection} aria-labelledby="new-h">
          <h2 id="new-h">{org ? "Start another organisation" : "Create an organisation"}</h2>
          <p>For a separate company or client. You will own it, and can switch between organisations at the top of the console.</p>
          <CreateOrgForm />
        </section>

        {teamPasswordSet() && (
          <section className={s.teamSection} aria-labelledby="team-h">
            <h2 id="team-h">Nexify team</h2>
            <p>Built this deployment? Enter the old console password to join the organisation that holds the demo sites and the first docks, as an owner.</p>
            <JoinTeamForm />
          </section>
        )}
      </div>
    </div>
  );
}
