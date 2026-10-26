export function installHudLayout(): void {
  const pill = document.getElementById("cityStatusPill");
  const contents = document.getElementById("cityStatusContents");
  if (pill && contents) {
    let targetWidth = 0;
    let animation: Animation | undefined;
    const measurePill = () => {
      const width = contents.offsetWidth + 2;
      if (Math.abs(width - targetWidth) < 1) return;
      const from = pill.offsetWidth;
      const initialized = targetWidth > 0;
      animation?.cancel();
      pill.style.width = `${width}px`;
      targetWidth = width;
      const reduced = document.body.dataset.materialMotion === "reduce" || matchMedia("(prefers-reduced-motion: reduce)").matches;
      if (initialized && !reduced) animation = pill.animate([{ width: `${from}px` }, { width: `${width}px` }], {
        duration: 240, easing: "cubic-bezier(.2,.7,.2,1)",
      });
      document.dispatchEvent(new Event("metroplex:hudlayoutchange"));
    };
    new ResizeObserver(measurePill).observe(contents);
    document.addEventListener("metroplex:themechange", measurePill);
    measurePill();
  }
  const launch = document.getElementById("heatBtn");
  if (launch) {
    const connection = document.querySelector<HTMLElement>(".city-connection-hint");
    const measure = () => {
      document.body.style.setProperty("--mp-info-launch-w", `${launch.offsetWidth}px`);
      const frame = document.getElementById("frame");
      const hud = document.getElementById("cityStatusHud");
      if (!frame || !hud) return;
      const bounds = frame.getBoundingClientRect();
      const scale = bounds.width / frame.clientWidth || 1;
      const right = [launch, connection].filter((node): node is HTMLElement => !!node && node.getBoundingClientRect().width > 0)
        .reduce((edge, node) => Math.min(edge, node.getBoundingClientRect().left), bounds.right);
      document.body.style.setProperty("--mp-status-max-width", `${Math.max(40, (right - hud.getBoundingClientRect().left) / scale - 12)}px`);
    };
    const observer = new ResizeObserver(measure);
    observer.observe(launch);
    if (connection) observer.observe(connection);
    window.addEventListener("resize", measure);
    document.addEventListener("metroplex:uiscalechange", measure);
    measure();
  }
  const tray = document.getElementById("topStatus");
  const frame = document.getElementById("frame");
  if (!tray || !frame) return;
  const tooltip = document.createElement("div");
  tooltip.id = "cityStatusTooltip";
  tooltip.setAttribute("role", "tooltip");
  tooltip.hidden = true;
  const title = document.createElement("strong");
  const value = document.createElement("span");
  const hint = document.createElement("small");
  tooltip.append(title, value, hint);
  frame.appendChild(tooltip);
  let active: HTMLElement | null = null;
  let timer = 0;
  const hide = () => {
    clearTimeout(timer);
    active?.removeAttribute("aria-describedby");
    active = null;
    tooltip.hidden = true;
  };
  const render = () => {
    if (!active?.isConnected) { hide(); return; }
    title.textContent = active.dataset.tooltipTitle ?? "";
    value.textContent = active.dataset.tooltipValue ?? "";
    hint.textContent = active.dataset.tooltipHint ?? "";
    tooltip.hidden = false;
    active.setAttribute("aria-describedby", tooltip.id);
    const scale = Number(getComputedStyle(document.documentElement).getPropertyValue("--ui-scale")) || 1;
    const bounds = frame.getBoundingClientRect();
    const target = active.getBoundingClientRect();
    const width = Math.min(260, bounds.width / scale - 24);
    tooltip.style.width = `${width}px`;
    tooltip.style.left = `${Math.max(12, Math.min((target.left - bounds.left) / scale, bounds.width / scale - width - 12))}px`;
    const below = (target.bottom - bounds.top) / scale + 8;
    tooltip.style.top = `${below + tooltip.offsetHeight < bounds.height / scale - 12 ? below : Math.max(12, (target.top - bounds.top) / scale - tooltip.offsetHeight - 8)}px`;
  };
  const show = (event: Event) => {
    const target = (event.target as HTMLElement).closest<HTMLElement>(".status");
    if (!target || active === target) return;
    hide(); active = target;
    if (event.type === "focusin") render();
    else timer = window.setTimeout(render, 250);
  };
  tray.addEventListener("pointerover", show);
  tray.addEventListener("focusin", show);
  tray.addEventListener("pointerleave", hide);
  tray.addEventListener("focusout", hide);
  tray.addEventListener("click", hide);
  window.addEventListener("resize", hide);
  window.addEventListener("blur", hide);
  document.addEventListener("scroll", hide, true);
  document.addEventListener("metroplex:uiscalechange", hide);
  document.addEventListener("metroplex:hudlayoutchange", hide);
  new MutationObserver(() => { if (active && !tooltip.hidden) render(); }).observe(tray, {
    subtree: true, attributes: true, attributeFilter: ["data-tooltip-title", "data-tooltip-value", "data-tooltip-hint"],
  });
}
