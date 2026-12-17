const state = {
  maxThreads: 1,
  experiments: [],
  activeExpId: null,
  selectedRunIndex: -1,
  isRunning: false,
  chart: null,
};

const el = {
  maxThreadsValue: document.getElementById("maxThreadsValue"),
  activeExpBadge: document.getElementById("activeExpBadge"),
  createExpForm: document.getElementById("createExpForm"),
  expIdInput: document.getElementById("expIdInput"),
  expPSelect: document.getElementById("expPSelect"),
  createExpBtn: document.getElementById("createExpBtn"),
  expSwitcher: document.getElementById("expSwitcher"),
  runForm: document.getElementById("runForm"),
  nInput: document.getElementById("nInput"),
  runBtn: document.getElementById("runBtn"),
  runBtnText: document.getElementById("runBtnText"),
  errorBanner: document.getElementById("errorBanner"),
  modeBadge: document.getElementById("modeBadge"),
  statTotal: document.getElementById("statTotal"),
  statAverage: document.getElementById("statAverage"),
  statMin: document.getElementById("statMin"),
  statMax: document.getElementById("statMax"),
  statSeqTime: document.getElementById("statSeqTime"),
  statParTime: document.getElementById("statParTime"),
  statSpeedup: document.getElementById("statSpeedup"),
  statFaster: document.getElementById("statFaster"),
  chartNote: document.getElementById("chartNote"),
  rankCards: document.getElementById("rankCards"),
  rankSummaryNote: document.getElementById("rankSummaryNote"),
  historyBody: document.getElementById("historyBody"),
  timingChart: document.getElementById("timingChart"),
};

function showError(msg) {
  if (!msg) {
    el.errorBanner.hidden = true;
    el.errorBanner.textContent = "";
    return;
  }
  el.errorBanner.textContent = msg;
  el.errorBanner.hidden = false;
}

function formatMs(val) {
  if (typeof val !== "number" || !Number.isFinite(val)) return "—";
  if (val > 0 && val < 0.01) return `${val.toFixed(6)} ms`;
  if (val < 1) return `${val.toFixed(4)} ms`;
  return `${val.toFixed(3)} ms`;
}

function formatMsRaw(val) {
  if (typeof val !== "number" || !Number.isFinite(val)) return "—";
  if (val > 0 && val < 0.01) return val.toFixed(6);
  if (val < 1) return val.toFixed(4);
  return val.toFixed(3);
}

function getFasterLabel(run) {
  if (run.par_time_ms < run.seq_time_ms) return { text: "Parallel", cls: "faster-parallel" };
  if (run.seq_time_ms < run.par_time_ms) return { text: "Sequential", cls: "faster-sequential" };
  return { text: "Tie", cls: "" };
}

function getActiveExperiment() {
  return state.experiments.find((exp) => exp.id === state.activeExpId) || null;
}

function populatePSelect(maxThreads) {
  el.expPSelect.textContent = "";
  for (let p = 1; p <= maxThreads; p++) {
    const opt = document.createElement("option");
    opt.value = String(p);
    opt.textContent = `${p}`;
    el.expPSelect.appendChild(opt);
  }
  el.expPSelect.value = String(Math.min(4, maxThreads));
}

function initChart() {
  if (typeof Chart === "undefined") {
    el.chartNote.textContent = "Chart.js failed to load from CDN.";
    return;
  }

  state.chart = new Chart(el.timingChart.getContext("2d"), {
    type: "line",
    data: {
      datasets: [
        {
          label: "Sequential (ms)",
          data: [],
          borderColor: "#f59e0b",
          backgroundColor: "rgba(245, 158, 11, 0.18)",
          borderWidth: 2,
          pointRadius: 4,
          pointHoverRadius: 6,
          tension: 0.15,
        },
        {
          label: "Parallel (ms)",
          data: [],
          borderColor: "#38bdf8",
          backgroundColor: "rgba(56, 189, 248, 0.18)",
          borderWidth: 2,
          pointRadius: 4,
          pointHoverRadius: 6,
          tension: 0.15,
        },
      ],
    },
    options: {
      responsive: true,
      maintainAspectRatio: false,
      interaction: {
        mode: "nearest",
        intersect: false,
      },
      scales: {
        x: {
          type: "linear",
          title: {
            display: true,
            text: "Dataset Size (N)",
            color: "#8fa0bb",
          },
          ticks: {
            color: "#8fa0bb",
          },
          grid: {
            color: "rgba(143, 160, 187, 0.12)",
          },
        },
        y: {
          beginAtZero: true,
          title: {
            display: true,
            text: "Time (ms)",
            color: "#8fa0bb",
          },
          ticks: {
            color: "#8fa0bb",
          },
          grid: {
            color: "rgba(143, 160, 187, 0.12)",
          },
        },
      },
      plugins: {
        legend: {
          labels: {
            color: "#e6edf7",
          },
        },
        tooltip: {
          callbacks: {
            title(items) {
              if (!items.length) return "";
              return `N = ${Number(items[0].parsed.x).toLocaleString()}`;
            },
            label(item) {
              return `${item.dataset.label}: ${formatMs(item.parsed.y)}`;
            },
          },
        },
      },
    },
  });
}

function renderHeaderAndControls() {
  el.maxThreadsValue.textContent = String(state.maxThreads);
  const exp = getActiveExperiment();

  if (exp) {
    el.activeExpBadge.textContent = `${exp.id} (P=${exp.p} locked)`;
  } else {
    el.activeExpBadge.textContent = "None";
  }

  el.expSwitcher.textContent = "";
  if (state.experiments.length === 0) {
    const opt = document.createElement("option");
    opt.value = "";
    opt.textContent = "No experiments yet";
    el.expSwitcher.appendChild(opt);
    el.expSwitcher.disabled = true;
  } else {
    el.expSwitcher.disabled = false;
    for (const item of state.experiments) {
      const opt = document.createElement("option");
      opt.value = item.id;
      opt.textContent = `${item.id} — P=${item.p} (${item.runs.length} ${item.runs.length === 1 ? "run" : "runs"})`;
      el.expSwitcher.appendChild(opt);
    }
    el.expSwitcher.value = state.activeExpId || "";
  }

  el.runBtn.disabled = !exp || state.isRunning;
  el.runBtn.classList.toggle("loading", state.isRunning);
  el.runBtnText.textContent = state.isRunning ? "Running..." : "Run";
}

function renderSummary(run) {
  if (!run) {
    el.modeBadge.hidden = true;
    el.statTotal.textContent = "—";
    el.statAverage.textContent = "—";
    el.statMin.textContent = "—";
    el.statMax.textContent = "—";
    el.statSeqTime.textContent = "—";
    el.statParTime.textContent = "—";
    el.statSpeedup.textContent = "—";
    el.statFaster.textContent = "—";
    el.statFaster.className = "metric-value";
    return;
  }

  const isScatter = run.mode === "scatter";
  el.modeBadge.textContent = isScatter ? "MPI_Scatter" : "MPI_Scatterv";
  el.modeBadge.className = `mode-badge ${isScatter ? "mode-scatter" : "mode-scatterv"}`;
  el.modeBadge.hidden = false;

  el.statTotal.textContent = Number(run.global.total).toLocaleString();
  el.statAverage.textContent = Number(run.global.average).toFixed(2);
  el.statMin.textContent = String(run.global.min);
  el.statMax.textContent = String(run.global.max);
  el.statSeqTime.textContent = formatMs(run.seq_time_ms);
  el.statParTime.textContent = formatMs(run.par_time_ms);
  el.statSpeedup.textContent = run.par_time_ms > 0 ? `${Number(run.speedup).toFixed(3)}x` : "N/A";

  const faster = getFasterLabel(run);
  el.statFaster.textContent = faster.text;
  el.statFaster.className = `metric-value ${faster.cls}`;
}

function renderRankCards(run) {
  el.rankCards.textContent = "";
  if (!run) {
    const empty = document.createElement("p");
    empty.className = "empty-state";
    empty.textContent = "No run selected yet.";
    el.rankCards.appendChild(empty);
    el.rankSummaryNote.textContent = "Previews capped at 20 items per process";
    return;
  }

  el.rankSummaryNote.textContent = `Showing N=${Number(run.n).toLocaleString()} across P=${run.p} (previews capped at 20 items)`;

  for (const r of run.ranks) {
    const card = document.createElement("div");
    card.className = "rank-card";

    const head = document.createElement("div");
    head.className = "rank-head";

    const title = document.createElement("span");
    title.className = "rank-title";
    title.textContent = `Rank ${r.rank}`;

    const count = document.createElement("span");
    count.className = "rank-count";
    count.textContent = `${Number(r.count).toLocaleString()} ${r.count === 1 ? "item" : "items"}`;

    head.append(title, count);

    const preview = document.createElement("div");
    preview.className = "rank-preview";
    if (r.count === 0) {
      preview.textContent = "[] (empty slice)";
    } else if (r.count > r.preview.length) {
      preview.textContent = `[${r.preview.join(", ")}, … (+${(r.count - r.preview.length).toLocaleString()} more)]`;
    } else {
      preview.textContent = `[${r.preview.join(", ")}]`;
    }

    const stats = document.createElement("div");
    stats.className = "rank-stats";

    const sumEl = document.createElement("span");
    const sumLbl = document.createElement("strong");
    sumLbl.textContent = "sum ";
    sumEl.append(sumLbl, Number(r.sum).toLocaleString());

    const minEl = document.createElement("span");
    const minLbl = document.createElement("strong");
    minLbl.textContent = "min ";
    minEl.append(minLbl, r.min === null ? "—" : String(r.min));

    const maxEl = document.createElement("span");
    const maxLbl = document.createElement("strong");
    maxLbl.textContent = "max ";
    maxEl.append(maxLbl, r.max === null ? "—" : String(r.max));

    stats.append(sumEl, minEl, maxEl);
    card.append(head, preview, stats);
    el.rankCards.appendChild(card);
  }
}

function renderChart(exp) {
  if (!state.chart) return;

  if (!exp || exp.runs.length === 0) {
    state.chart.data.datasets[0].data = [];
    state.chart.data.datasets[1].data = [];
    state.chart.update();
    el.chartNote.textContent = exp
      ? `No runs yet for ${exp.id} (P=${exp.p})`
      : "Create an experiment and run workloads to plot Sequential vs Parallel";
    return;
  }

  const sorted = [...exp.runs].sort((a, b) => a.n - b.n);
  state.chart.data.datasets[0].data = sorted.map((r) => ({ x: r.n, y: r.seq_time_ms }));
  state.chart.data.datasets[1].data = sorted.map((r) => ({ x: r.n, y: r.par_time_ms }));
  state.chart.update();
  el.chartNote.textContent = `${exp.id} · constant P=${exp.p} · sorted by N`;
}

function renderHistory(exp) {
  el.historyBody.textContent = "";
  if (!exp || exp.runs.length === 0) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 11;
    td.className = "empty-cell";
    td.textContent = "No runs recorded for this experiment.";
    tr.appendChild(td);
    el.historyBody.appendChild(tr);
    return;
  }

  exp.runs.forEach((run, idx) => {
    const tr = document.createElement("tr");
    if (idx === state.selectedRunIndex) {
      tr.className = "active-row";
    }
    tr.addEventListener("click", () => {
      state.selectedRunIndex = idx;
      render();
    });

    const faster = getFasterLabel(run);
    const cells = [
      { text: String(idx + 1) },
      { text: Number(run.n).toLocaleString() },
      { text: run.mode === "scatter" ? "MPI_Scatter" : "MPI_Scatterv" },
      { text: Number(run.global.total).toLocaleString() },
      { text: Number(run.global.average).toFixed(2) },
      { text: String(run.global.min) },
      { text: String(run.global.max) },
      { text: formatMsRaw(run.seq_time_ms) },
      { text: formatMsRaw(run.par_time_ms) },
      { text: run.par_time_ms > 0 ? `${Number(run.speedup).toFixed(3)}x` : "N/A" },
      { text: faster.text, cls: faster.cls },
    ];

    for (const c of cells) {
      const td = document.createElement("td");
      td.textContent = c.text;
      if (c.cls) td.className = c.cls;
      tr.appendChild(td);
    }

    el.historyBody.appendChild(tr);
  });
}

function render() {
  const exp = getActiveExperiment();
  if (exp && exp.runs.length > 0) {
    if (state.selectedRunIndex < 0 || state.selectedRunIndex >= exp.runs.length) {
      state.selectedRunIndex = exp.runs.length - 1;
    }
  } else {
    state.selectedRunIndex = -1;
  }

  const activeRun = exp && state.selectedRunIndex >= 0 ? exp.runs[state.selectedRunIndex] : null;
  renderHeaderAndControls();
  renderSummary(activeRun);
  renderRankCards(activeRun);
  renderChart(exp);
  renderHistory(exp);
}

async function fetchJson(url, options) {
  const resp = await fetch(url, options);
  const data = await resp.json().catch(() => ({}));
  if (!resp.ok) {
    throw new Error(data.error || `Request failed (${resp.status})`);
  }
  return data;
}

el.createExpForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  showError("");

  const p = Number.parseInt(el.expPSelect.value, 10);
  const id = el.expIdInput.value.trim();
  const payload = id ? { id, p } : { p };

  el.createExpBtn.disabled = true;
  try {
    const created = await fetchJson("/api/experiments", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(payload),
    });
    state.experiments.push(created);
    state.activeExpId = created.id;
    state.selectedRunIndex = -1;
    el.expIdInput.value = "";
    render();
  } catch (err) {
    showError(err.message);
  } finally {
    el.createExpBtn.disabled = false;
  }
});

el.expSwitcher.addEventListener("change", () => {
  showError("");
  state.activeExpId = el.expSwitcher.value || null;
  const exp = getActiveExperiment();
  state.selectedRunIndex = exp && exp.runs.length > 0 ? exp.runs.length - 1 : -1;
  render();
});

el.runForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  showError("");

  const exp = getActiveExperiment();
  if (!exp) {
    showError("Create an experiment first.");
    return;
  }

  const rawN = el.nInput.value.trim();
  const n = Number(rawN);
  if (!Number.isInteger(n) || n < 1 || n > 2147483647) {
    showError("Please enter a whole integer N >= 1.");
    return;
  }

  state.isRunning = true;
  renderHeaderAndControls();

  try {
    const result = await fetchJson(`/api/experiments/${encodeURIComponent(exp.id)}/run`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ n }),
    });
    exp.runs.push(result);
    state.selectedRunIndex = exp.runs.length - 1;
  } catch (err) {
    showError(err.message);
  } finally {
    state.isRunning = false;
    render();
  }
});

async function init() {
  initChart();
  try {
    const [sys, experiments] = await Promise.all([
      fetchJson("/api/system"),
      fetchJson("/api/experiments"),
    ]);
    state.maxThreads = sys.max_threads || 1;
    populatePSelect(state.maxThreads);
    state.experiments = Array.isArray(experiments) ? experiments : [];
    if (state.experiments.length > 0) {
      state.activeExpId = state.experiments[0].id;
      const first = state.experiments[0];
      state.selectedRunIndex = first.runs.length > 0 ? first.runs.length - 1 : -1;
    }
  } catch (err) {
    showError(`Failed to connect to server: ${err.message}`);
  }
  render();
}

init();