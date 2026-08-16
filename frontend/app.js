// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  LIMO DB — Web Dashboard Application Logic
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

const API_BASE = window.location.origin;

let currentDatasets = [];
let selectedDataset = null;
let currentSchema = [];

// DOM Elements
const datasetListEl = document.getElementById('dataset-list');
const schemaViewerEl = document.getElementById('schema-viewer');
const schemaColumnsEl = document.getElementById('schema-columns');

const selectTableEl = document.getElementById('select-table');
const selectColumnsEl = document.getElementById('select-columns');
const selectAggFuncEl = document.getElementById('select-agg-func');
const selectAggColEl = document.getElementById('select-agg-col');
const selectGroupByEl = document.getElementById('select-groupby');
const filterColEl = document.getElementById('filter-col');
const filterOpEl = document.getElementById('filter-op');
const filterValEl = document.getElementById('filter-val');
const sortColEl = document.getElementById('sort-col');
const sortDirEl = document.getElementById('sort-dir');
const queryLimitEl = document.getElementById('query-limit');

const jsonEditorEl = document.getElementById('json-query-editor');
const tableWrapperEl = document.getElementById('table-wrapper');
const resultBadgesEl = document.getElementById('result-badges');
const resultStatsEl = document.getElementById('result-stats');

const statQueriesEl = document.getElementById('stat-queries');
const statLatencyEl = document.getElementById('stat-latency');
const statHitrateEl = document.getElementById('stat-hitrate');
const statRowsEl = document.getElementById('stat-rows');

// Toast Notification
function showToast(message, type = 'success') {
    const toast = document.getElementById('toast');
    toast.textContent = message;
    toast.className = `toast show toast-${type}`;
    setTimeout(() => {
        toast.className = 'toast';
    }, 3500);
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  1. Datasets & Schema Management
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
async function fetchDatasets() {
    try {
        const res = await fetch(`${API_BASE}/api/datasets`);
        if (!res.ok) throw new Error('Failed to fetch datasets');
        currentDatasets = await res.json();
        renderDatasetList();
        updateTableDropdowns();
        if (currentDatasets.length > 0 && !selectedDataset) {
            selectDataset(currentDatasets[0].name);
        }
    } catch (err) {
        datasetListEl.innerHTML = `<div class="empty-state"><p style="color:var(--danger)">Error loading datasets: ${err.message}</p></div>`;
    }
}

function renderDatasetList() {
    if (currentDatasets.length === 0) {
        datasetListEl.innerHTML = '<div class="loading-placeholder">No datasets loaded.</div>';
        return;
    }

    datasetListEl.innerHTML = currentDatasets.map(ds => `
        <div class="dataset-item ${ds.name === selectedDataset ? 'active' : ''}" onclick="selectDataset('${ds.name}')">
            <span class="dataset-name">📊 ${ds.name}</span>
            <span class="dataset-badge">${ds.rows.toLocaleString()} rows</span>
        </div>
    `).join('');
}

function selectDataset(name) {
    selectedDataset = name;
    renderDatasetList();
    selectTableEl.value = name;

    const ds = currentDatasets.find(d => d.name === name);
    if (ds) {
        currentSchema = ds.schema || [];
        renderSchemaViewer(currentSchema);
        updateColumnDropdowns(currentSchema);
        syncVisualToJson();
    }
}

function renderSchemaViewer(schema) {
    schemaViewerEl.style.display = 'block';
    schemaColumnsEl.innerHTML = schema.map(col => `
        <div class="col-badge">
            <span>${col.name}</span>
            <span class="col-type-tag type-${col.type}">${col.type}</span>
        </div>
    `).join('');
}

function updateTableDropdowns() {
    selectTableEl.innerHTML = currentDatasets.map(ds => `
        <option value="${ds.name}" ${ds.name === selectedDataset ? 'selected' : ''}>${ds.name}</option>
    `).join('');
}

function updateColumnDropdowns(schema) {
    const colOptions = schema.map(c => `<option value="${c.name}">${c.name} (${c.type})</option>`).join('');
    const emptyOption = '<option value="">-- None --</option>';

    selectColumnsEl.innerHTML = schema.map(c => `<option value="${c.name}">${c.name}</option>`).join('');
    selectAggColEl.innerHTML = `<option value="*">* (All / Count)</option>` + colOptions;
    selectGroupByEl.innerHTML = emptyOption + colOptions;
    filterColEl.innerHTML = emptyOption + colOptions;
    sortColEl.innerHTML = emptyOption + colOptions;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  2. Query Builder Synchronization (Visual ↔ JSON)
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
function getVisualQueryObject() {
    const table = selectTableEl.value || selectedDataset || "students";
    const query = { table: table };

    // Select Columns or Aggregation
    const selectedCols = Array.from(selectColumnsEl.selectedOptions).map(o => o.value);
    const aggFunc = selectAggFuncEl.value;
    const aggCol = selectAggColEl.value;

    const selectArr = [];
    if (selectedCols.length > 0) {
        selectArr.push(...selectedCols);
    }
    if (aggFunc) {
        selectArr.push({
            function: aggFunc,
            column: aggCol || "*",
            alias: `${aggFunc}(${aggCol || '*'})`
        });
    }
    if (selectArr.length > 0) {
        query.select = selectArr;
    }

    // Filter
    const fCol = filterColEl.value;
    const fOp = filterOpEl.value;
    const fVal = filterValEl.value.trim();
    if (fCol && fVal) {
        let parsedVal = fVal;
        if (!isNaN(fVal) && fVal !== '') {
            parsedVal = fVal.includes('.') ? parseFloat(fVal) : parseInt(fVal, 10);
        } else if (fVal.toLowerCase() === 'true') parsedVal = true;
        else if (fVal.toLowerCase() === 'false') parsedVal = false;

        query.filter = {
            column: fCol,
            operator: fOp,
            value: parsedVal
        };
    }

    // Group By
    const groupBy = selectGroupByEl.value;
    if (groupBy) {
        query.groupBy = [groupBy];
    }

    // Order By
    const sortCol = sortColEl.value;
    const sortDir = sortDirEl.value;
    if (sortCol) {
        query.orderBy = {
            column: sortCol,
            direction: sortDir
        };
    }

    // Limit
    const limitVal = parseInt(queryLimitEl.value, 10);
    if (!isNaN(limitVal) && limitVal > 0) {
        query.limit = limitVal;
    }

    return query;
}

function syncVisualToJson() {
    const q = getVisualQueryObject();
    jsonEditorEl.value = JSON.stringify(q, null, 2);
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  3. Execute Query & Render Results
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
async function executeQuery() {
    const activeTab = document.querySelector('.tab-btn.active').dataset.tab;
    let queryPayload;

    if (activeTab === 'json') {
        try {
            queryPayload = JSON.parse(jsonEditorEl.value);
        } catch (e) {
            showToast('Invalid JSON in query editor', 'error');
            return;
        }
    } else {
        queryPayload = getVisualQueryObject();
    }

    tableWrapperEl.innerHTML = `
        <div class="empty-state">
            <div class="pulse-dot" style="width:16px;height:16px;margin-bottom:12px"></div>
            <h3>Scanning Column Store...</h3>
        </div>
    `;

    try {
        const res = await fetch(`${API_BASE}/api/query`, {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(queryPayload)
        });

        const data = await res.json();
        if (!res.ok) {
            throw new Error(data.error || 'Query execution failed');
        }

        renderResults(data);
        fetchMetrics();
    } catch (err) {
        tableWrapperEl.innerHTML = `
            <div class="empty-state">
                <div class="empty-icon" style="color:var(--danger)">⚠️</div>
                <h3 style="color:var(--danger)">Query Execution Error</h3>
                <p style="color:var(--text-muted)">${err.message}</p>
            </div>
        `;
        showToast(err.message, 'error');
    }
}

function renderResults(result) {
    const { columns, rows, executionTimeMs, rowsScanned, rowsReturned, cacheHit } = result;

    // Badges
    resultBadgesEl.innerHTML = `
        <span class="badge ${cacheHit ? 'badge-cache-hit' : 'badge-cache-miss'}">
            ${cacheHit ? '⚡ CACHE HIT (RAM)' : '🔍 CACHE MISS (SCANNED)'}
        </span>
    `;

    resultStatsEl.innerHTML = `
        <span>Latency: <strong>${executionTimeMs.toFixed(3)} ms</strong></span> | 
        <span>Scanned: <strong>${rowsScanned.toLocaleString()}</strong></span> | 
        <span>Returned: <strong>${rowsReturned.toLocaleString()}</strong></span>
    `;

    if (!rows || rows.length === 0) {
        tableWrapperEl.innerHTML = `
            <div class="empty-state">
                <div class="empty-icon">📭</div>
                <h3>0 Rows Matching Query</h3>
                <p>The query executed successfully in ${executionTimeMs.toFixed(2)} ms, but returned no rows.</p>
            </div>
        `;
        return;
    }

    const headers = columns.map(c => `<th>${c.name} <span class="col-type-tag type-${c.type}">${c.type}</span></th>`).join('');
    const rowsHtml = rows.map(r => `
        <tr>
            ${columns.map(c => `<td>${r[c.name] !== undefined ? r[c.name] : ''}</td>`).join('')}
        </tr>
    `).join('');

    tableWrapperEl.innerHTML = `
        <table class="data-table">
            <thead><tr>${headers}</tr></thead>
            <tbody>${rowsHtml}</tbody>
        </table>
    `;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  4. Metrics Polling
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
async function fetchMetrics() {
    try {
        const res = await fetch(`${API_BASE}/api/metrics`);
        if (!res.ok) return;
        const m = await res.json();

        statQueriesEl.textContent = m.totalQueries.toLocaleString();
        statLatencyEl.innerHTML = `${m.avgLatencyMs.toFixed(2)} <span class="unit">ms</span>`;
        statHitrateEl.textContent = `${m.cache.hitRate.toFixed(1)}%`;
        statRowsEl.textContent = m.totalRows.toLocaleString();
    } catch (e) {
        // Silent fallback
    }
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  5. Action Handlers (Snapshot, Clear Cache, Load CSV)
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
async function triggerSnapshot() {
    try {
        const res = await fetch(`${API_BASE}/api/snapshot`, { method: 'POST' });
        const data = await res.json();
        if (res.ok) {
            showToast('💾 Snapshot saved to disk (data/snapshot.ldb)');
        } else {
            showToast(data.error || 'Snapshot failed', 'error');
        }
    } catch (e) {
        showToast(e.message, 'error');
    }
}

async function clearCache() {
    try {
        const res = await fetch(`${API_BASE}/api/cache/clear`, { method: 'POST' });
        if (res.ok) {
            showToast('🧹 Query cache invalidated');
            fetchMetrics();
        }
    } catch (e) {
        showToast(e.message, 'error');
    }
}

async function loadDatasetFromCSV() {
    const name = document.getElementById('input-new-tablename').value.trim();
    const filePath = document.getElementById('input-csv-path').value.trim();

    if (!name || !filePath) {
        showToast('Please provide both table name and CSV path', 'error');
        return;
    }

    try {
        const res = await fetch(`${API_BASE}/api/datasets/load`, {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ name, filePath })
        });
        const data = await res.json();
        if (res.ok) {
            showToast(`✅ Loaded dataset '${name}' into memory`);
            fetchDatasets();
            fetchMetrics();
            document.getElementById('input-new-tablename').value = '';
            document.getElementById('input-csv-path').value = '';
        } else {
            showToast(data.error || 'Failed to load dataset', 'error');
        }
    } catch (e) {
        showToast(e.message, 'error');
    }
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  6. Event Listeners Initialization
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
document.addEventListener('DOMContentLoaded', () => {
    fetchDatasets();
    fetchMetrics();
    setInterval(fetchMetrics, 3000);

    // Tab Switching
    document.querySelectorAll('.tab-btn').forEach(btn => {
        btn.addEventListener('click', () => {
            document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
            document.querySelectorAll('.tab-pane').forEach(p => p.classList.remove('active'));
            btn.classList.add('active');
            const target = document.getElementById(`tab-${btn.dataset.tab}`);
            if (target) target.classList.add('active');

            if (btn.dataset.tab === 'json') {
                syncVisualToJson();
            }
        });
    });

    // Form Change listeners to sync JSON
    [
        selectTableEl, selectColumnsEl, selectAggFuncEl, selectAggColEl,
        selectGroupByEl, filterColEl, filterOpEl, filterValEl,
        sortColEl, sortDirEl, queryLimitEl
    ].forEach(input => {
        input.addEventListener('change', syncVisualToJson);
        input.addEventListener('input', syncVisualToJson);
    });

    selectTableEl.addEventListener('change', (e) => {
        selectDataset(e.target.value);
    });

    document.getElementById('btn-clear-filter').addEventListener('click', () => {
        filterColEl.value = '';
        filterValEl.value = '';
        syncVisualToJson();
    });

    document.getElementById('btn-run-query').addEventListener('click', executeQuery);
    document.getElementById('btn-snapshot').addEventListener('click', triggerSnapshot);
    document.getElementById('btn-clear-cache').addEventListener('click', clearCache);
    document.getElementById('btn-refresh-datasets').addEventListener('click', fetchDatasets);
    document.getElementById('btn-load-dataset').addEventListener('click', loadDatasetFromCSV);
});
