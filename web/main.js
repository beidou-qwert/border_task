/* ==========================================================================
   BORDER TASK — 下载页交互
   - 从 versions.txt 读取版本，失败时使用内置数据
   - 版本卡片、右侧筛选、滚动进入、顶栏状态
   ========================================================================== */

(() => {
  "use strict";

  let activeFilter = "all";

  const FALLBACK = [
    {
      version: "alpha0.2.7",
      date: "2026-11-29",
      size: 11087475,
      summary: "模型与贴图落盘加密，运行时在内存解密",
    },
    {
      version: "alpha0.2.6",
      date: "2026-11-29",
      size: 6349559,
      summary: "场景换成草地与蓝花楹，工厂模型彻底弃用",
    },
    {
      version: "alpha0.2.5",
      date: "2026-11-29",
      size: 905811,
      summary: "启动更干净，帧率更稳：双击不再弹黑窗，场景绘制更省，稳定 60 帧",
    },
    {
      version: "alpha0.2.4",
      date: "2026-11-22",
      size: 897079,
      summary: "界面全面换新",
    },
  ];

  const COPY = {
    "alpha0.2.7": {
      title: "资源加密",
      badge: "当前版本",
      text: "模型与贴图以密文安装，游戏运行时在内存里解密，不产生临时明文文件。画面和玩法与 0.2.6 一致。",
    },
    "alpha0.2.6": {
      title: "草地与蓝花楹",
      badge: "场景重做",
      text: "工厂厂房、机械与货箱全部移除。现在的训练场是一片开阔草地，一棵蓝花楹直接长在草上，树叶带透明边缘。",
    },
    "alpha0.2.5": {
      title: "稳定 60 帧",
      badge: "渲染优化",
      text: "双击不再弹出命令行窗口；静态合批把场景绘制压到很少的批次，高刷新率屏幕也稳定在 60 帧。",
    },
    "alpha0.2.4": {
      title: "现代界面",
      badge: "UI 重做",
      text: "奶油色底、陶土橙与抗锯齿字体；主菜单、设置页和游戏内 HUD 全面换新。",
    },
  };

  const list = document.querySelector("#version-list");
  const filterList = document.querySelector("#version-filter");
  const versionCount = document.querySelector("#version-count");
  const header = document.querySelector(".site-header");

  if (!list) return;

  const escapeHtml = (value) =>
    String(value).replace(/[&<>"']/g, (ch) => ({
      "&": "&amp;",
      "<": "&lt;",
      ">": "&gt;",
      '"': "&quot;",
      "'": "&#39;",
    }[ch]));

  const formatMB = (bytes) => `${(Number(bytes) / 1048576).toFixed(2)} MB`;

  const versionWeight = (version) => {
    const m = /^alpha(\d+)\.(\d+)\.(\d+)$/.exec(version);
    if (!m) return 0;
    return Number(m[1]) * 1e6 + Number(m[2]) * 1e3 + Number(m[3]);
  };

  const parseManifest = (text) => {
    const rows = [];
    for (const raw of text.split(/\r?\n/)) {
      const line = raw.trim();
      if (!line || line.startsWith("#")) continue;
      if (line.startsWith("BTPKG-MANIFEST") || line.startsWith("latest ")) continue;
      const fields = line.split("|");
      if (fields.length < 6) continue;
      const [version, size, , , date, summary] = fields;
      if (!/^alpha\d+\.\d+\.\d+$/.test(version)) continue;
      rows.push({
        version,
        date,
        size: Number(size) || 0,
        summary,
      });
    }
    return rows.sort((a, b) => versionWeight(b.version) - versionWeight(a.version));
  };

  const renderFilters = (rows) => {
    if (!filterList) return;
    const chips = [
      `<button class="filter-chip${activeFilter === "all" ? " is-active" : ""}" type="button" data-filter="all">全部版本</button>`,
      ...rows.map((row) => (
        `<button class="filter-chip${activeFilter === row.version ? " is-active" : ""}" type="button" data-filter="${escapeHtml(row.version)}">${escapeHtml(row.version)}</button>`
      )),
    ];
    filterList.innerHTML = chips.join("");
    applyFilter(activeFilter);
  };

  const applyFilter = (value) => {
    activeFilter = value || "all";
    const cards = Array.from(list.querySelectorAll(".version-card"));
    let visible = 0;

    for (const card of cards) {
      const show = activeFilter === "all" || card.dataset.version === activeFilter;
      card.classList.toggle("is-hidden", !show);
      if (show) visible += 1;
    }

    if (filterList) {
      for (const chip of filterList.querySelectorAll(".filter-chip")) {
        chip.classList.toggle("is-active", chip.dataset.filter === activeFilter);
      }
    }
    if (versionCount) versionCount.textContent = `${visible} 个版本`;
  };

  const render = (rows) => {
    if (!Array.isArray(rows) || rows.length === 0) return;
    const latest = rows[0].version;

    const versionLabel = latest.replace(/^alpha/, "");
    const currentVersion = document.querySelector("#current-version");
    if (currentVersion) currentVersion.textContent = versionLabel;

    list.innerHTML = rows.map((row) => {
      const copy = COPY[row.version] || {};
      const isCurrent = row.version === latest;
      const title = copy.title || row.summary || row.version;
      const text = copy.text || row.summary || "可在启动器中选择此版本。";
      const badge = isCurrent ? (copy.badge || "当前版本") : (copy.badge || "可用");

      return `
        <article class="version-card${isCurrent ? " is-current" : ""}" data-version="${escapeHtml(row.version)}">
          <div class="version-date">${escapeHtml(row.date)}</div>
          <div>
            <div class="version-title-row">
              <h3>${escapeHtml(row.version)}</h3>
              <span class="version-badge">${escapeHtml(badge)}</span>
            </div>
            <h4>${escapeHtml(title)}</h4>
            <p>${escapeHtml(text)}</p>
          </div>
          <div class="version-size">${formatMB(row.size)}</div>
        </article>`;
    }).join("");

    renderFilters(rows);
    initReveal();
  };

  const loadVersions = async () => {
    try {
      const response = await fetch("versions.txt", { cache: "no-store" });
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      const text = await response.text();
      const rows = parseManifest(text);
      if (!rows.length) throw new Error("empty manifest");
      render(rows);
    } catch (error) {
      console.warn("[BORDER TASK] versions.txt 不可用，使用内置版本数据。", error);
      render(FALLBACK);
    }
  };

  const initHeader = () => {
    if (!header) return;
    const update = () => header.classList.toggle("is-scrolled", window.scrollY > 16);
    update();
    window.addEventListener("scroll", update, { passive: true });
  };

  const initReveal = () => {
    const nodes = document.querySelectorAll(".reveal:not(.is-visible)");
    if (!nodes.length) return;

    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches || !("IntersectionObserver" in window)) {
      nodes.forEach((node) => node.classList.add("is-visible"));
      return;
    }

    const observer = new IntersectionObserver((entries, obs) => {
      for (const entry of entries) {
        if (!entry.isIntersecting) continue;
        entry.target.classList.add("is-visible");
        obs.unobserve(entry.target);
      }
    }, { threshold: 0.12, rootMargin: "0px 0px -6% 0px" });

    nodes.forEach((node) => observer.observe(node));
  };

  const initHero = () => {
    const bg = document.querySelector(".hero-bg");
    if (!bg || window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    if (!window.matchMedia("(pointer: fine)").matches) return;

    let frame = 0;
    let targetX = 0;
    let targetY = 0;

    const apply = () => {
      frame = 0;
      bg.style.transform = `scale(1.015) translate3d(${targetX}px, ${targetY}px, 0)`;
    };

    window.addEventListener("pointermove", (event) => {
      targetX = (event.clientX / window.innerWidth - 0.5) * -10;
      targetY = (event.clientY / window.innerHeight - 0.5) * -6;
      if (!frame) frame = requestAnimationFrame(apply);
    }, { passive: true });
  };

  if (filterList) {
    filterList.addEventListener("click", (event) => {
      const chip = event.target.closest("[data-filter]");
      if (!chip) return;
      applyFilter(chip.dataset.filter);
    });
  }

  const year = document.querySelector("#year");
  if (year) year.textContent = String(new Date().getFullYear());

  initHeader();
  initHero();
  loadVersions();
})();
