// Articles keep the existing native facts/routes renderer. This controller gives
// that renderer, the React adviser report and the feed one shared reading area.
type NewsWindow = Window & {
  MetroplexNews?: { closeTop(): boolean; showList(): void };
  MetroplexRegional?: { close(): void };
  markCityFeedRead?(): void;
};

export function openNewsReport(): void {
  document.getElementById("articleLayer")?.classList.remove("open", "is-expanded");
  document.body.dataset.newsCompactView = "detail";
  window.dispatchEvent(new Event("metroplex:reportopen"));
}

export function showNewsList(): void {
  document.getElementById("feedPanel")?.classList.add("open");
  document.body.dataset.newsCompactView = "list";
  (window as NewsWindow).markCityFeedRead?.();
  document.dispatchEvent(new Event("metroplex:hudlayoutchange"));
}

export function installNewsWorkspace(): void {
  const article = document.getElementById("articleLayer");
  const feed = document.getElementById("feedPanel");
  if (!article || !feed) return;
  const english = () => !(((window as unknown as { MetroplexI18n?: { locale: string } }).MetroplexI18n?.locale ?? document.documentElement.lang) || "ja").toLowerCase().startsWith("ja");
  let wasFeedOpen = false;
  let frame = 0;
  const closeReport = () => window.dispatchEvent(new Event("metroplex:news-close-report"));
  const sync = () => {
    frame = 0;
    const listOpen = feed.classList.contains("open");
    const detailOpen = article.classList.contains("open") || !!document.getElementById("mpHudReport");
    if (listOpen && !wasFeedOpen) (window as NewsWindow).MetroplexRegional?.close();
    if (!listOpen) document.body.dataset.newsCompactView = "detail";
    const scale = Number(getComputedStyle(document.documentElement).getPropertyValue("--ui-scale")) || 1;
    const bounds = document.getElementById("frame")?.getBoundingClientRect();
    const clusterWidth = Number.parseFloat(getComputedStyle(document.body).getPropertyValue("--mp-hud-cluster")) || 396;
    document.body.dataset.newsLayout = (bounds?.width ?? innerWidth) / scale - clusterWidth - 32 < 720 ? "compact" : "columns";
    document.body.dataset.newsOpen = listOpen || detailOpen ? "true" : "false";
    document.body.dataset.newsDetail = detailOpen ? "true" : "false";
    document.body.dataset.newsList = String(listOpen);
    document.querySelectorAll<HTMLElement>("[data-news-feed-button]").forEach(button => {
      button.setAttribute("aria-expanded", String(listOpen));
      const badge = document.getElementById("feedBadge");
      button.dataset.unread = String(!!badge && !badge.hidden);
    });
    feed.querySelectorAll<HTMLElement>("[data-feed-id]").forEach(card => {
      const liveItem = (card as HTMLElement & { liveFeedItem?: { relatedItems?: Array<{ id?: unknown }> } }).liveFeedItem;
      const articleId = article.dataset.articleId;
      const selected = article.classList.contains("open") && !!articleId &&
        (card.dataset.feedId === articleId || !!liveItem?.relatedItems?.some(member => String(member.id) === articleId));
      card.classList.toggle("is-selected", selected);
      if (selected) card.setAttribute("aria-current", "true");
      else card.removeAttribute("aria-current");
    });
    const expand = document.getElementById("articleExpand");
    if (expand) {
      const expanded = article.classList.contains("is-expanded");
      expand.textContent = expanded ? (english() ? "Restore" : "戻す") : (english() ? "Expand" : "拡大");
      expand.setAttribute("aria-pressed", String(expanded));
    }
    if (listOpen && !wasFeedOpen && !detailOpen) {
      feed.querySelector<HTMLButtonElement>("[data-feed-id]")?.click();
      document.body.dataset.newsCompactView = "list";
    }
    const labels: Record<string, string> = english() ? { all: "All", news: "City news", alerts: "Issues", good: "Good news" } :
      { all: "すべて", news: "街の変化", alerts: "課題", good: "朗報" };
    feed.querySelectorAll<HTMLElement>(".feed-filter").forEach(button => {
      const label = labels[button.dataset.tier ?? "all"];
      if (button.textContent !== label) button.textContent = label;
    });
    const filterLabel = document.getElementById("feedFilterLabel");
    const selectedFilter = feed.querySelector<HTMLElement>(".feed-filter.active");
    if (filterLabel) {
      const selected = labels[selectedFilter?.dataset.tier ?? "all"];
      filterLabel.textContent = selected;
      filterLabel.setAttribute("aria-label", english() ? `Filter: ${selected}` : `フィルター: ${selected}`);
    }
    const heading = feed.querySelector(".panel-head > span");
    if (heading) heading.textContent = english() ? "City news" : "都市ニュース";
    const back = document.getElementById("articleListBack");
    if (back) back.textContent = english() ? "List" : "一覧へ";
    wasFeedOpen = listOpen;
  };
  const schedule = () => { if (!frame) frame = requestAnimationFrame(sync); };
  const observer = new MutationObserver(schedule);
  observer.observe(article, { attributes: true, attributeFilter: ["class", "data-article-id"] });
  observer.observe(feed, { attributes: true, attributeFilter: ["class"] });
  const hud = document.getElementById("metroplexHudRoot");
  if (hud) observer.observe(hud, { childList: true, subtree: true });
  const list = document.getElementById("feedList");
  if (list) observer.observe(list, { childList: true });
  const badge = document.getElementById("feedBadge");
  if (badge) observer.observe(badge, { attributes: true, childList: true });
  window.addEventListener("metroplex:articleopen", () => {
    closeReport();
    (window as NewsWindow).MetroplexRegional?.close();
    document.body.dataset.newsCompactView = "detail";
    schedule();
  });
  window.addEventListener("metroplex:reportopen", () => { (window as NewsWindow).MetroplexRegional?.close(); schedule(); });
  window.addEventListener("resize", schedule);
  document.addEventListener("metroplex:uiscalechange", schedule);
  document.addEventListener("metroplex:localechange", schedule);
  document.getElementById("articleExpand")?.addEventListener("click", () => {
    article.classList.toggle("is-expanded"); schedule();
  });
  document.getElementById("articleListBack")?.addEventListener("click", showNewsList);
  feed.querySelectorAll<HTMLButtonElement>(".feed-filter").forEach(button => button.addEventListener("click", () => {
    const menu = feed.querySelector<HTMLDetailsElement>(".feed-filter-menu");
    if (menu) menu.open = false;
    schedule();
  }));
  for (const id of ["heatBtn", "municipalitiesBtn"]) document.getElementById(id)?.addEventListener("click", () => feed.classList.remove("open"));
  (window as NewsWindow).MetroplexNews = {
    showList: showNewsList,
    closeTop() {
      if (article.classList.contains("is-expanded")) { article.classList.remove("is-expanded"); return true; }
      if (document.body.dataset.newsLayout === "compact" && document.body.dataset.newsCompactView === "list" && feed.classList.contains("open")) {
        feed.classList.remove("open"); document.body.dataset.newsCompactView = "detail"; return true;
      }
      if (article.classList.contains("open")) { article.classList.remove("open"); document.body.dataset.newsCompactView = "list"; return true; }
      if (document.getElementById("mpHudReport")) { closeReport(); document.body.dataset.newsCompactView = "list"; return true; }
      if (feed.classList.contains("open")) { feed.classList.remove("open"); return true; }
      return false;
    },
  };
  sync();
}
