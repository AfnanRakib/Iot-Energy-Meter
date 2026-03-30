const byId = (id) => document.getElementById(id);

let activeFilter = "24h";
let activeMeter = "combined";
let latestData = null;

const unitState = {
  current: "mA",
  power: "W",
  energy: "kWh",
};

function formatMoney(value) {
  return Number(value || 0).toFixed(2);
}

function formatDate(ms) {
  if (!ms || Number(ms) <= 0) return "N/A";
  return new Date(Number(ms)).toLocaleString();
}

function setStatus(message) {
  const status = byId("statusMessage");
  if (status) {
    status.textContent = message;
  }
}

function getMeterLabel(meter) {
  if (meter === "meter1") return "Meter 1";
  if (meter === "meter2") return "Meter 2";
  return "Total (Meter 1 + Meter 2)";
}

function updateSelectedMeterInfo() {
  const info = byId("selectedMeterInfo");
  if (info) {
    info.textContent = `Using: ${getMeterLabel(activeMeter)}`;
  }

  const profileMeter = byId("profileMeter");
  if (profileMeter) {
    profileMeter.textContent = getMeterLabel(activeMeter);
  }
}

function formatCurrent(valueMa) {
  const value = Number(valueMa || 0);
  if (unitState.current === "A") return `${(value / 1000).toFixed(3)} A`;
  return `${value.toFixed(2)} mA`;
}

function formatPower(valueW) {
  const value = Number(valueW || 0);
  if (unitState.power === "kW") return `${(value / 1000).toFixed(4)} kW`;
  return `${value.toFixed(2)} W`;
}

function formatEnergy(valueKwh, digits = 4) {
  const value = Number(valueKwh || 0);
  if (unitState.energy === "Wh") return `${(value * 1000).toFixed(1)} Wh`;
  return `${value.toFixed(digits)} kWh`;
}

function applyUnitLabels() {
  const currentLabel = byId("currentLabel");
  const powerLabel = byId("powerLabel");
  const totalEnergyLabel = byId("totalEnergyLabel");

  if (currentLabel) currentLabel.textContent = `Current (${unitState.current})`;
  if (powerLabel) powerLabel.textContent = `Power (${unitState.power})`;
  if (totalEnergyLabel) totalEnergyLabel.textContent = `Total Units (${unitState.energy})`;
}

function renderData(data) {
  latestData = data;

  byId("currentReading").textContent = formatCurrent(data.currentReading);
  byId("currentVoltage").textContent = `${Number(data.currentVoltage || 0).toFixed(3)} V`;
  byId("powerWatts").textContent = formatPower(data.powerWatts);
  byId("totalUnits").textContent = formatEnergy(data.totalUnits);
  byId("totalBillAmount").textContent = formatMoney(data.totalBillAmount);
  byId("pendingAmount").textContent = formatMoney(data.pendingAmount);
  byId("lastPaymentAmount").textContent = `Amount: ${formatMoney(data.lastPaymentAmount)}`;
  byId("lastPaymentUnits").textContent = `At units: ${formatEnergy(data.lastPaymentUnits)}`;
  byId("lastPaymentTime").textContent = `Date: ${formatDate(data.lastPaymentTime)}`;

  const profileRate = byId("profileRate");
  if (profileRate) {
    profileRate.textContent = `${Number(data.ratePerUnit || 0).toFixed(2)} INR / kWh`;
  }

  const profileLastUpdate = byId("profileLastUpdate");
  if (profileLastUpdate) {
    profileLastUpdate.textContent = formatDate(data.lastUpdateTime);
  }

  const usage24h = byId("usage24h");
  const usage7d = byId("usage7d");
  const usage30d = byId("usage30d");

  if (usage24h) usage24h.textContent = formatEnergy(data.current24hUsage);
  if (usage7d) usage7d.textContent = formatEnergy(data.current7daysUsage);
  if (usage30d) usage30d.textContent = formatEnergy(data.current30daysUsage);
}

function wireUnitSelectors() {
  const currentUnit = byId("currentUnit");
  const powerUnit = byId("powerUnit");
  const energyUnit = byId("energyUnit");

  if (currentUnit) {
    currentUnit.addEventListener("change", () => {
      unitState.current = currentUnit.value;
      applyUnitLabels();
      if (latestData) renderData(latestData);
      loadFilter(activeFilter).catch(() => null);
    });
  }

  if (powerUnit) {
    powerUnit.addEventListener("change", () => {
      unitState.power = powerUnit.value;
      applyUnitLabels();
      if (latestData) renderData(latestData);
    });
  }

  if (energyUnit) {
    energyUnit.addEventListener("change", () => {
      unitState.energy = energyUnit.value;
      applyUnitLabels();
      if (latestData) renderData(latestData);
      loadFilter(activeFilter).catch(() => null);
    });
  }
}

function wireMeterSelector() {
  const meterSelect = byId("meterSelect");
  if (!meterSelect) return;

  meterSelect.addEventListener("change", async () => {
    activeMeter = meterSelect.value || "combined";
    updateSelectedMeterInfo();
    try {
      await loadData();
    } catch (err) {
      setStatus(`Meter load error: ${err.message}`);
    }
  });
}

async function fetchJson(url, options) {
  const res = await fetch(url, options);
  if (!res.ok) {
    const body = await res.text();
    throw new Error(body || `HTTP ${res.status}`);
  }
  return res.json();
}

async function loadData() {
  const data = await fetchJson(`/api/data?meter=${encodeURIComponent(activeMeter)}`);
  renderData(data);
  setStatus("");

  await loadFilter(activeFilter);
}

async function loadFilter(type) {
  activeFilter = type;
  document.querySelectorAll(".filters button").forEach((btn) => {
    btn.classList.toggle("active", btn.dataset.type === type);
  });

  const data = await fetchJson(`/api/filter?type=${encodeURIComponent(type)}&meter=${encodeURIComponent(activeMeter)}`);
  byId("filteredUsage").textContent = `Usage: ${formatEnergy(data.usage)}`;
  byId("filteredCost").textContent = `Cost: ${formatMoney(data.cost)}`;
}

function wireFilters() {
  document.querySelectorAll(".filters button").forEach((btn) => {
    btn.addEventListener("click", () => {
      loadFilter(btn.dataset.type).catch((err) => {
        setStatus(`Filter error: ${err.message}`);
      });
    });
  });
}

async function boot() {
  wireMeterSelector();
  updateSelectedMeterInfo();
  wireUnitSelectors();
  applyUnitLabels();
  wireFilters();
  try {
    await loadData();
  } catch (err) {
    setStatus(`Load error: ${err.message}`);
  }
  setInterval(() => {
    loadData().catch(() => null);
  }, 2000);
}

async function generateBlockchainBill() {
  const btn = byId("generateBillBtn");
  const statusEl = byId("blockchainStatus");
  const txHashEl = byId("blockchainTxHash");
  const periodSelect = byId("billPeriod");
  
  if (!btn || !statusEl) return;
  
  try {
    btn.disabled = true;
    btn.classList.add("loading");
    statusEl.textContent = "⏳ Generating bill on blockchain...";
    statusEl.style.display = "block";
    txHashEl.style.display = "none";
    
    const period = periodSelect?.value || "24h";
    
    const result = await fetchJson("/api/blockchain/generate-bill", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ period, meter: activeMeter })
    });
    
    if (result.success) {
      statusEl.style.color = "#86efac";
      statusEl.textContent = `✓ Bill generated! Meter: ${getMeterLabel(result.bill_details.meter)}, Period: ${result.bill_details.period}, Amount: ₹${formatMoney(result.bill_details.bill_amount)}`;
      
      txHashEl.innerHTML = `<strong>Transaction:</strong> <a href="${result.explorer_url}" target="_blank" style="color: #60a5fa; text-decoration: none;">${result.tx_hash.substring(0, 16)}...</a>`;
      txHashEl.style.display = "block";
    } else {
      statusEl.style.color = "#fda4af";
      statusEl.textContent = `✗ Error: ${result.message || result.error}`;
    }
  } catch (err) {
    statusEl.style.color = "#fda4af";
    statusEl.textContent = `✗ Failed: ${err.message}`;
    statusEl.style.display = "block";
  } finally {
    btn.disabled = false;
    btn.classList.remove("loading");
  }
}

boot();
