(() => {
  "use strict";

  const MODULE_ID = "personaz";
  const PERSIST_DIR = "/data/adb/" + MODULE_ID;
  const CONFIG_PATH = PERSIST_DIR + "/config.json";
  const FALLBACK_CONFIG_PATH = "/data/adb/modules/" + MODULE_ID + "/config.json";
  const DISABLE_FLAG = PERSIST_DIR + "/disable";
  const MODULE_DISABLE_FLAG = "/data/adb/modules/" + MODULE_ID + "/disable";
  const LOG_PATH = PERSIST_DIR + "/logs/" + MODULE_ID + ".log";

  const HARD_EXCLUDED = new Set([
    "android",
    "system_server",
    "com.android.systemui",
    "com.android.settings",
    "com.android.phone",
    "com.android.nfc",
    "com.google.android.gms",
    "com.google.android.gsf",
    "com.android.vending"
  ]);

  const DEFAULT_CONFIG = {
    schema_version: 1,
    module_id: MODULE_ID,
    settings: {
      logging_enabled: true,
      log_max_bytes: 524288,
      safe_mode: false,
      allow_global_resetprop: false,
      protect_sensitive_packages: true
    },
    profiles: [
      {
        id: "flagship_gaming",
        label: "Flagship Gaming (ROG Phone 9 Pro)",
        brand: "asus",
        manufacturer: "asus",
        model: "ASUS_AI2501",
        device: "AI2501",
        product: "WW_AI2501",
        hardware: "qcom",
        board: "sun",
        fingerprint: "asus/WW_AI2501/AI2501:15/AQ3A.240812.002/35.1810.1810.172:user/release-keys",
        security_patch: "2025-01-05",
        soc_model: "SM8750",
        soc_manufacturer: "QTI"
      },
      {
        id: "pixel_reference",
        label: "Pixel Reference (Pixel 9 Pro)",
        brand: "google",
        manufacturer: "Google",
        model: "Pixel 9 Pro",
        device: "caiman",
        product: "caiman",
        hardware: "caiman",
        board: "caiman",
        fingerprint: "google/caiman/caiman:15/AP4A.250105.002/12701944:user/release-keys",
        security_patch: "2025-01-05",
        soc_model: "Tensor G4",
        soc_manufacturer: "Google"
      },
      {
        id: "midrange_baseline",
        label: "Mid-Range Baseline (Galaxy A55 5G)",
        brand: "samsung",
        manufacturer: "samsung",
        model: "SM-A556B",
        device: "a55x",
        product: "a55xnsxx",
        hardware: "s5e8845",
        board: "s5e8845",
        fingerprint: "samsung/a55xnsxx/a55x:14/UP1A.231005.007/A556BXXU6AYB2:user/release-keys",
        security_patch: "2025-02-01",
        soc_model: "Exynos 1480",
        soc_manufacturer: "Samsung"
      },
      {
        id: "stock_passthrough",
        label: "Disabled / Stock Passthrough",
        brand: "",
        manufacturer: "",
        model: "",
        device: "",
        product: "",
        hardware: "",
        board: "",
        fingerprint: "",
        security_patch: "",
        soc_model: "",
        soc_manufacturer: ""
      }
    ],
    apps: {}
  };

  const hasKsuBridge = () => typeof window.ksu !== "undefined" && typeof window.ksu.exec === "function";

  let cbSeq = 0;
  function ksuExec(cmd, options = {}) {
    if (!hasKsuBridge()) {
      return Promise.resolve({ errno: 127, stdout: "", stderr: "ksu.exec bridge unavailable" });
    }
    return new Promise((resolve) => {
      const cbName = "__personaz_cb_" + Date.now() + "_" + (++cbSeq);
      window[cbName] = (errno, stdout, stderr) => {
        delete window[cbName];
        resolve({
          errno: Number(errno) || 0,
          stdout: typeof stdout === "string" ? stdout : "",
          stderr: typeof stderr === "string" ? stderr : ""
        });
      };
      try {
        window.ksu.exec(cmd, JSON.stringify(options), cbName);
      } catch (err) {
        delete window[cbName];
        resolve({ errno: 1, stdout: "", stderr: String(err) });
      }
    });
  }

  function shellQuote(arg) {
    return "'" + String(arg).replace(/'/g, "'\\''") + "'";
  }

  function utf8ToBase64(text) {
    const bytes = new TextEncoder().encode(text);
    let binary = "";
    for (let i = 0; i < bytes.length; i++) {
      binary += String.fromCharCode(bytes[i]);
    }
    return btoa(binary);
  }

  function showToast(msg) {
    const el = document.getElementById("toast");
    el.textContent = msg;
    el.classList.remove("hidden");
    clearTimeout(showToast._t);
    showToast._t = setTimeout(() => el.classList.add("hidden"), 2600);
  }

  let state = {
    config: structuredClone(DEFAULT_CONFIG),
    packages: [],
    gamePackages: new Set(),
    editingProfileId: null,
    safeMode: false
  };

  async function loadConfig() {
    if (!hasKsuBridge()) {
      state.config = structuredClone(DEFAULT_CONFIG);
      return;
    }
    const res = await ksuExec(
      "if [ -f " + shellQuote(CONFIG_PATH) + " ]; then cat " + shellQuote(CONFIG_PATH) +
      "; elif [ -f " + shellQuote(FALLBACK_CONFIG_PATH) + " ]; then cat " + shellQuote(FALLBACK_CONFIG_PATH) + "; fi"
    );
    if (res.errno === 0 && res.stdout.trim()) {
      try {
        const parsed = JSON.parse(res.stdout);
        state.config = {
          ...structuredClone(DEFAULT_CONFIG),
          ...parsed,
          settings: { ...DEFAULT_CONFIG.settings, ...(parsed.settings || {}) },
          profiles: Array.isArray(parsed.profiles) ? parsed.profiles : structuredClone(DEFAULT_CONFIG.profiles),
          apps: parsed.apps && typeof parsed.apps === "object" ? parsed.apps : {}
        };
      } catch (_e) {
        showToast("Config JSON was invalid; using defaults until saved.");
      }
    }
  }

  async function saveConfig() {
    const jsonText = JSON.stringify(state.config, null, 2);
    if (!hasKsuBridge()) {
      showToast("No KSU bridge: use Export JSON to save config manually.");
      return;
    }
    const b64 = utf8ToBase64(jsonText);
    const cmd = "mkdir -p " + shellQuote(PERSIST_DIR) + " && echo " + shellQuote(b64) +
      " | base64 -d > " + shellQuote(CONFIG_PATH) + ".tmp && mv -f " +
      shellQuote(CONFIG_PATH) + ".tmp " + shellQuote(CONFIG_PATH) + " && chmod 0644 " + shellQuote(CONFIG_PATH);
    const res = await ksuExec(cmd);
    if (res.errno === 0) {
      showToast("Saved config to " + CONFIG_PATH);
      refreshStatus();
    } else {
      showToast("Save failed: " + (res.stderr || "errno " + res.errno));
    }
  }

  async function loadPackages() {
    if (!hasKsuBridge()) {
      state.packages = Object.keys(state.config.apps || {}).sort();
      state.gamePackages = new Set();
      renderApps();
      renderForceStopSelect();
      return;
    }
    const includeSystem = document.getElementById("show-system").checked;
    const cmd = includeSystem
      ? "pm list packages | sed 's/^package://' | sort"
      : "pm list packages -3 | sed 's/^package://' | sort";
    const res = await ksuExec(cmd);
    if (res.errno === 0) {
      state.packages = res.stdout
        .split(/\r?\n/)
        .map((line) => line.replace(/^package:/, "").trim())
        .filter((pkg) => Boolean(pkg) && !HARD_EXCLUDED.has(pkg))
        .sort();
      renderApps();
      renderForceStopSelect();
      detectInstalledGames();
    } else {
      showToast("Failed to list installed packages.");
    }
  }

  async function detectInstalledGames() {
    if (!hasKsuBridge()) return;
    const cmd = "dumpsys package packages 2>/dev/null | awk '/^  Package /{pkg=$2} /category=GAME|FLAG_IS_GAME/{print pkg}' | tr -d '[]' | sort -u";
    const res = await ksuExec(cmd);
    if (res.errno === 0 && res.stdout.trim()) {
      state.gamePackages = new Set(
        res.stdout.split(/\r?\n/).map((line) => line.trim()).filter(Boolean)
      );
      renderApps();
    }
  }

  function renderApps() {
    const query = document.getElementById("app-search").value.trim().toLowerCase();
    const gamesOnly = document.getElementById("games-only").checked;
    const list = document.getElementById("apps-list");
    list.innerHTML = "";

    const filtered = state.packages.filter((pkg) => {
      if (HARD_EXCLUDED.has(pkg)) return false;
      if (gamesOnly && !state.gamePackages.has(pkg)) return false;
      if (query && !pkg.toLowerCase().includes(query)) return false;
      return true;
    });

    if (filtered.length === 0) {
      const empty = document.createElement("div");
      empty.className = "card muted";
      if (!hasKsuBridge()) {
        empty.textContent = "Open PersonaZ inside KernelSU or APatch WebUI to list the real apps and games installed on your phone.";
      } else if (gamesOnly && state.gamePackages.size === 0) {
        empty.textContent = "No Android category=GAME apps detected yet. Uncheck Games only to browse all installed user apps.";
      } else {
        empty.textContent = "No installed packages match your filter.";
      }
      list.appendChild(empty);
      return;
    }

    for (const pkg of filtered) {
      const excluded = HARD_EXCLUDED.has(pkg);
      const rule = state.config.apps[pkg] || {
        enabled: false,
        profile_id: state.config.profiles[0] ? state.config.profiles[0].id : "stock_passthrough",
        spoof_build: true,
        spoof_props: true,
        custom_overrides: {}
      };

      const card = document.createElement("div");
      card.className = "card app-item";

      const top = document.createElement("div");
      top.className = "row-between";

      const info = document.createElement("div");
      const title = document.createElement("div");
      title.className = "app-pkg mono";
      title.textContent = pkg;
      const sub = document.createElement("div");
      sub.className = "app-sub";
      const isGame = state.gamePackages.has(pkg);
      const statusText = excluded
        ? "Hard-excluded system / Play Services package"
        : (rule.enabled ? "Spoofing enabled" : "Untouched (stock identity)");
      sub.textContent = isGame ? "Game · " + statusText : statusText;
      info.appendChild(title);
      info.appendChild(sub);

      const toggleLabel = document.createElement("label");
      toggleLabel.className = "switch";
      const toggle = document.createElement("input");
      toggle.type = "checkbox";
      toggle.checked = !excluded && Boolean(rule.enabled);
      toggle.disabled = excluded;
      toggle.addEventListener("change", () => {
        state.config.apps[pkg] = {
          ...rule,
          enabled: toggle.checked
        };
        const nextStatus = toggle.checked ? "Spoofing enabled" : "Untouched (stock identity)";
        sub.textContent = isGame ? "Game · " + nextStatus : nextStatus;
        updateStatsCount();
        renderForceStopSelect();
      });
      const slider = document.createElement("span");
      slider.className = "slider";
      toggleLabel.appendChild(toggle);
      toggleLabel.appendChild(slider);

      top.appendChild(info);
      top.appendChild(toggleLabel);
      card.appendChild(top);

      if (!excluded) {
        const controls = document.createElement("div");
        controls.className = "toolbar";
        controls.style.marginBottom = "0";

        const select = document.createElement("select");
        select.className = "input";
        for (const p of state.config.profiles) {
          const opt = document.createElement("option");
          opt.value = p.id;
          opt.textContent = p.label || p.id;
          if (p.id === rule.profile_id) opt.selected = true;
          select.appendChild(opt);
        }
        select.addEventListener("change", () => {
          state.config.apps[pkg] = {
            ...(state.config.apps[pkg] || rule),
            profile_id: select.value
          };
        });

        const buildLabel = document.createElement("label");
        buildLabel.className = "checkbox-inline";
        const buildCb = document.createElement("input");
        buildCb.type = "checkbox";
        buildCb.checked = rule.spoof_build !== false;
        buildCb.addEventListener("change", () => {
          state.config.apps[pkg] = {
            ...(state.config.apps[pkg] || rule),
            spoof_build: buildCb.checked
          };
        });
        buildLabel.appendChild(buildCb);
        buildLabel.appendChild(document.createTextNode("Build"));

        const propsLabel = document.createElement("label");
        propsLabel.className = "checkbox-inline";
        const propsCb = document.createElement("input");
        propsCb.type = "checkbox";
        propsCb.checked = rule.spoof_props !== false;
        propsCb.addEventListener("change", () => {
          state.config.apps[pkg] = {
            ...(state.config.apps[pkg] || rule),
            spoof_props: propsCb.checked
          };
        });
        propsLabel.appendChild(propsCb);
        propsLabel.appendChild(document.createTextNode("Props"));

        controls.appendChild(select);
        controls.appendChild(buildLabel);
        controls.appendChild(propsLabel);
        card.appendChild(controls);
      }

      list.appendChild(card);
    }
  }

  function renderProfiles() {
    const list = document.getElementById("profiles-list");
    list.innerHTML = "";
    for (const p of state.config.profiles) {
      const card = document.createElement("div");
      card.className = "card";

      const header = document.createElement("div");
      header.className = "row-between";

      const meta = document.createElement("div");
      const title = document.createElement("strong");
      title.textContent = p.label || p.id;
      const sub = document.createElement("div");
      sub.className = "app-sub mono";
      sub.textContent = p.id + (p.model ? " · " + p.model : " · passthrough") + (p.soc_model ? " · " + p.soc_model : "");
      meta.appendChild(title);
      meta.appendChild(sub);

      const actions = document.createElement("div");
      actions.className = "editor-actions";

      const editBtn = document.createElement("button");
      editBtn.type = "button";
      editBtn.className = "btn btn-secondary";
      editBtn.textContent = "Edit";
      editBtn.addEventListener("click", () => openProfileEditor(p));

      const dupBtn = document.createElement("button");
      dupBtn.type = "button";
      dupBtn.className = "btn btn-secondary";
      dupBtn.textContent = "Duplicate";
      dupBtn.addEventListener("click", () => {
        const copy = { ...p, id: p.id + "_copy_" + Math.floor(Math.random() * 90 + 10), label: (p.label || p.id) + " (Copy)" };
        state.config.profiles.push(copy);
        renderProfiles();
        renderApps();
        showToast("Duplicated profile " + copy.id);
      });

      const delBtn = document.createElement("button");
      delBtn.type = "button";
      delBtn.className = "btn btn-danger";
      delBtn.textContent = "Delete";
      delBtn.addEventListener("click", () => {
        if (state.config.profiles.length <= 1) {
          showToast("Keep at least one profile.");
          return;
        }
        state.config.profiles = state.config.profiles.filter((x) => x.id !== p.id);
        renderProfiles();
        renderApps();
        showToast("Deleted profile " + p.id);
      });

      actions.appendChild(editBtn);
      actions.appendChild(dupBtn);
      actions.appendChild(delBtn);
      header.appendChild(meta);
      header.appendChild(actions);
      card.appendChild(header);
      list.appendChild(card);
    }
  }

  function openProfileEditor(profile) {
    const form = document.getElementById("profile-editor");
    document.getElementById("editor-title").textContent = profile ? "Edit Profile" : "New Profile";
    state.editingProfileId = profile ? profile.id : null;
    const fields = ["id", "label", "brand", "manufacturer", "model", "device", "product", "hardware", "board", "security_patch", "soc_model", "soc_manufacturer", "fingerprint"];
    for (const f of fields) {
      form.elements[f].value = profile && profile[f] ? profile[f] : "";
    }
    form.classList.remove("hidden");
    form.scrollIntoView({ behavior: "smooth", block: "nearest" });
  }

  function renderForceStopSelect() {
    const sel = document.getElementById("force-stop-pkg");
    sel.innerHTML = "";
    const enabled = Object.keys(state.config.apps).filter((k) => state.config.apps[k].enabled);
    const items = enabled.length > 0 ? enabled : state.packages;
    for (const pkg of items) {
      const opt = document.createElement("option");
      opt.value = pkg;
      opt.textContent = pkg;
      sel.appendChild(opt);
    }
  }

  function updateStatsCount() {
    const count = Object.values(state.config.apps).filter((a) => a && a.enabled).length;
    document.getElementById("stat-count").textContent = String(count);
  }

  async function refreshStatus() {
    updateStatsCount();
    if (!hasKsuBridge()) {
      document.getElementById("stat-zygisk").textContent = "Preview (no bridge)";
      document.getElementById("stat-sdk").textContent = "-";
      document.getElementById("stat-safemode").textContent = state.safeMode ? "Enabled" : "Inactive";
      document.getElementById("log-output").textContent = "Open inside KernelSU or APatch WebUI to stream live logs from " + LOG_PATH;
      return;
    }
    const probeCmd = [
      'if [ -d /data/adb/modules/zygisksu ] && [ ! -f /data/adb/modules/zygisksu/disable ]; then echo "Zygisk Next";',
      'elif [ -d /data/adb/modules/rezygisk ] && [ ! -f /data/adb/modules/rezygisk/disable ]; then echo "ReZygisk";',
      'elif [ -d /data/adb/modules/neozygisk ] && [ ! -f /data/adb/modules/neozygisk/disable ]; then echo "NeoZygisk";',
      'elif magisk --sqlite "SELECT value FROM settings WHERE key=\'zygisk\'" 2>/dev/null | grep -q "value=1"; then echo "Magisk Zygisk";',
      'else echo "Not detected"; fi',
      'echo "---SDK---"',
      'getprop ro.build.version.sdk',
      'echo "---SAFE---"',
      'if [ -f ' + shellQuote(DISABLE_FLAG) + ' ] || [ -f ' + shellQuote(MODULE_DISABLE_FLAG) + ' ]; then echo "ON"; else echo "OFF"; fi',
      'echo "---LOGS---"',
      'tail -n 120 ' + shellQuote(LOG_PATH) + ' 2>/dev/null || echo "(no logs yet)"'
    ].join("\n");
    const res = await ksuExec(probeCmd);
    if (res.errno === 0) {
      const [zPart, rest1 = ""] = res.stdout.split("---SDK---");
      const [sdkPart, rest2 = ""] = rest1.split("---SAFE---");
      const [safePart, logPart = ""] = rest2.split("---LOGS---");
      document.getElementById("stat-zygisk").textContent = zPart.trim() || "Unknown";
      document.getElementById("stat-sdk").textContent = sdkPart.trim() || "-";
      state.safeMode = safePart.trim() === "ON";
      document.getElementById("stat-safemode").textContent = state.safeMode ? "Enabled" : "Inactive";
      document.getElementById("log-output").textContent = logPart.trim() || "(no logs yet)";
    }
  }

  function wireUi() {
    if (!hasKsuBridge()) {
      document.getElementById("fallback-banner").classList.remove("hidden");
    }

    document.querySelectorAll(".tab").forEach((btn) => {
      btn.addEventListener("click", () => {
        document.querySelectorAll(".tab").forEach((b) => {
          b.classList.remove("active");
          b.setAttribute("aria-selected", "false");
        });
        btn.classList.add("active");
        btn.setAttribute("aria-selected", "true");
        const target = btn.dataset.tab;
        document.getElementById("tab-apps").classList.toggle("hidden", target !== "apps");
        document.getElementById("tab-profiles").classList.toggle("hidden", target !== "profiles");
        document.getElementById("tab-status").classList.toggle("hidden", target !== "status");
        if (target === "status") refreshStatus();
      });
    });

    document.getElementById("btn-save").addEventListener("click", saveConfig);
    document.getElementById("app-search").addEventListener("input", renderApps);
    document.getElementById("games-only").addEventListener("change", renderApps);
    document.getElementById("show-system").addEventListener("change", loadPackages);
    document.getElementById("btn-reload-apps").addEventListener("click", loadPackages);

    document.getElementById("btn-new-profile").addEventListener("click", () => openProfileEditor(null));
    document.getElementById("btn-cancel-profile").addEventListener("click", () => {
      document.getElementById("profile-editor").classList.add("hidden");
    });

    document.getElementById("profile-editor").addEventListener("submit", (e) => {
      e.preventDefault();
      const form = e.currentTarget;
      const entry = {
        id: form.elements.id.value.trim().replace(/[^a-zA-Z0-9_-]/g, "_"),
        label: form.elements.label.value.trim(),
        brand: form.elements.brand.value.trim(),
        manufacturer: form.elements.manufacturer.value.trim(),
        model: form.elements.model.value.trim(),
        device: form.elements.device.value.trim(),
        product: form.elements.product.value.trim(),
        hardware: form.elements.hardware.value.trim(),
        board: form.elements.board.value.trim(),
        security_patch: form.elements.security_patch.value.trim(),
        soc_model: form.elements.soc_model.value.trim(),
        soc_manufacturer: form.elements.soc_manufacturer.value.trim(),
        fingerprint: form.elements.fingerprint.value.trim()
      };
      if (!entry.id) {
        showToast("Profile ID is required.");
        return;
      }
      if (!entry.label) entry.label = entry.id;
      const idx = state.config.profiles.findIndex((p) => p.id === (state.editingProfileId || entry.id));
      if (idx >= 0) {
        state.config.profiles[idx] = entry;
      } else {
        state.config.profiles.push(entry);
      }
      form.classList.add("hidden");
      renderProfiles();
      renderApps();
      showToast("Updated profile " + entry.id + ". Tap Save Config to persist.");
    });

    document.getElementById("btn-export-profiles").addEventListener("click", () => {
      const blob = new Blob([JSON.stringify(state.config.profiles, null, 2)], { type: "application/json" });
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = "personaz-profiles.json";
      a.click();
      URL.revokeObjectURL(url);
      showToast("Exported personaz-profiles.json");
    });

    document.getElementById("input-import-profiles").addEventListener("change", async (e) => {
      const file = e.target.files && e.target.files[0];
      if (!file) return;
      try {
        const text = await file.text();
        const data = JSON.parse(text);
        const incoming = Array.isArray(data) ? data : (Array.isArray(data.profiles) ? data.profiles : []);
        if (incoming.length === 0) {
          showToast("No valid profiles found in JSON file.");
          return;
        }
        for (const item of incoming) {
          if (!item || !item.id) continue;
          const idx = state.config.profiles.findIndex((p) => p.id === item.id);
          if (idx >= 0) state.config.profiles[idx] = item;
          else state.config.profiles.push(item);
        }
        renderProfiles();
        renderApps();
        showToast("Imported " + incoming.length + " profile(s).");
      } catch (_err) {
        showToast("Failed to parse JSON file.");
      }
      e.target.value = "";
    });

    document.getElementById("btn-force-stop").addEventListener("click", async () => {
      const pkg = document.getElementById("force-stop-pkg").value;
      if (!pkg) return;
      if (!hasKsuBridge()) {
        showToast("Preview: would run am force-stop " + pkg);
        return;
      }
      const res = await ksuExec("am force-stop " + shellQuote(pkg));
      showToast(res.errno === 0 ? "Force-stopped " + pkg : "Force-stop failed");
    });

    document.getElementById("btn-toggle-safemode").addEventListener("click", async () => {
      if (!hasKsuBridge()) {
        state.safeMode = !state.safeMode;
        refreshStatus();
        return;
      }
      const cmd = state.safeMode
        ? "rm -f " + shellQuote(DISABLE_FLAG) + " " + shellQuote(MODULE_DISABLE_FLAG)
        : "mkdir -p " + shellQuote(PERSIST_DIR) + " && touch " + shellQuote(DISABLE_FLAG);
      const res = await ksuExec(cmd);
      if (res.errno === 0) {
        showToast(state.safeMode ? "Safe mode disabled" : "Safe mode enabled");
        refreshStatus();
      }
    });

    document.getElementById("btn-refresh-logs").addEventListener("click", refreshStatus);
  }

  async function init() {
    wireUi();
    await loadConfig();
    renderProfiles();
    await loadPackages();
    await refreshStatus();
  }

  init();
})();
