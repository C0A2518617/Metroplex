import type { ButtonHTMLAttributes } from "react";

const paths: Record<string, string> = {
  Straight:'M4 20 20 4', Curve:'M4 20C4 10 10 4 20 4', Freeform:'M3 18c3-7 6 2 9-4s5-8 9-6', Grid:'M4 4h16v16H4zM4 10h16M4 15h16M10 4v16M15 4v16',
  Snap:'M5 4h4v7a3 3 0 0 0 6 0V4h4v7a7 7 0 0 1-14 0zM5 8h4M15 8h4',
  Angle:'M4 20h16M4 20 16 6M11 20a7 7 0 0 0-2-5', Rotate:'M4 4v6h6M4.5 10A8 8 0 1 1 6 17',
  Anarchy:'M12 3.5 2.5 20h19zM12 10v4.5M12 17v.2', Upgrade:'M8 3v18m-4-4 4 4 4-4M16 21V3m-4 4 4-4 4 4',
  Brush:'M14 4l6 6-8 8-6-6zM6 12c-2 2-3 5-3 8 3 0 6-1 8-3', Marquee:'M4 5h16v14H4z', Fill:'M4 12 12 4l8 8-8 8zM19 16v5',
  Undo:'M8 5 3 10l5 5M3 10h11a6 6 0 0 1 0 12h-3', Redo:'M16 5l5 5-5 5M21 10H10a6 6 0 0 0 0 12h3',
  Surface:'M2 16h20M5 16v-3h14v3', Elevated:'M2 9h20M6 9v11M18 9v11M2 20h20', Underground:'M2 7h20M5 13h14v6H5z',
  Terrain:'M2 19l6-8 4 5 3-4 7 7z', Single:'M12 5v14M5 12h14', Row:'M4 5v14M12 5v14M20 5v14',
  Align:'M3 19 19 3M7 7l10 10M4 4h5M4 4v5M20 20h-5M20 20v-5',
  Settings:'M4 6h16M4 12h16M4 18h16M8 3v6M16 9v6M10 15v6', Roadside:'M6 3v18M18 3v18M12 4v3M12 10v3M12 16v3',
};

export function ConstructionIcon({ name }: { name: string }) {
  return <svg className="mp-option-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true"><path d={paths[name] ?? paths.Settings} /></svg>;
}

export function ConstructionOption({ icon, label, ...props }: ButtonHTMLAttributes<HTMLButtonElement> & { icon: string; label: string }) {
  return <button type="button" {...props} className={`mp-option-button ${props.className ?? ""}`} aria-label={label} title={props.title ? `${label} · ${props.title}` : label}>
    <ConstructionIcon name={icon} />
  </button>;
}
