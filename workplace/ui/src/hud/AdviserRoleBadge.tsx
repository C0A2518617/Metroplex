import type { CSSProperties } from "react";
import type { DepartmentId } from "./adviserModel";

// Department identity stays constant while the portrait and notification mark
// change with the adviser's mood and reports.
const roles: Record<DepartmentId, { icon: string; color: string }> = {
  fire: { icon: "Fire", color: "#ffab78" },
  police: { icon: "Police", color: "#98b6e2" },
  health: { icon: "Healthcare", color: "#e5a9b9" },
  education: { icon: "Education", color: "#baa9e3" },
  utilities: { icon: "Electricity", color: "#f2cf70" },
  transport: { icon: "Rail", color: "#a0cddd" },
  planning: { icon: "Buildings", color: "#a8cda3" },
  finance: { icon: "Budget", color: "#e3c686" },
};

export function AdviserRoleBadge({ department }: { department: DepartmentId }) {
  const role = roles[department];
  return <span className="mp-face-role" data-department={department} aria-hidden="true"
    style={{ "--mp-role-color": role.color } as CSSProperties}>
    <span data-ui-icon={role.icon} data-ui-icon-size="20" />
  </span>;
}
