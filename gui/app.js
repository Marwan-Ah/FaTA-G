const state = { overview: null, circuits: [], reports: [], currentReport: null, activeJobId: null,
  jobTimer: null, faultPage: 0, faultFilter: 'all', faultQuery: '', showAllPatterns: false };

const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];
const esc = value => String(value ?? '').replace(/[&<>"']/g, ch => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[ch]));
const fmt = value => Number(value ?? 0).toLocaleString('en-US');
const pct = value => `${String(value ?? '0.00%').replace(/%?$/, '%')}`;
const cleanMetric = value => Number.parseFloat(String(value ?? '0').replace('%','')) || 0;
const shortDate = value => { if (!value) return '—'; const date = new Date(value); return Number.isNaN(date.valueOf()) ? value : date.toLocaleString([], {month:'short',day:'numeric',hour:'2-digit',minute:'2-digit'}); };

async function api(url, options = {}) {
  const response = await fetch(url, { cache: 'no-store', ...options,
    headers: { ...(options.body ? {'Content-Type':'application/json'} : {}), ...(options.headers || {}) } });
  const data = await response.json().catch(() => ({}));
  if (!response.ok) throw new Error(data.error || `Request failed (${response.status})`);
  return data;
}

function toast(message, kind = '') {
  const item = document.createElement('div'); item.className = `toast ${kind}`; item.textContent = message;
  $('#toast-region').append(item); setTimeout(() => item.remove(), 4200);
}

function go(view, addHistory = true) {
  const valid = ['overview','circuits','analyze','reports','guide'].includes(view) ? view : 'overview';
  $$('.view').forEach(section => section.classList.toggle('active', section.id === `view-${valid}`));
  $$('.nav-item').forEach(button => button.classList.toggle('active', button.dataset.view === valid));
  const title = {overview:'Overview',circuits:'Circuit library',analyze:'New analysis',reports:'Reports',guide:'Project guide'}[valid];
  $('#page-title').textContent = title; $('#sidebar').classList.remove('open');
  if (addHistory && location.hash !== `#${valid}`) history.pushState(null, '', `#${valid}`);
  window.scrollTo({top:0,behavior:'smooth'});
  if (valid === 'reports' && !state.reports.length) loadReports();
}

function bindNavigation() {
  $$('.nav-item').forEach(button => button.addEventListener('click', () => go(button.dataset.view)));
  $$('[data-navigate]').forEach(button => button.addEventListener('click', () => go(button.dataset.navigate)));
  $('.brand').addEventListener('click', event => { event.preventDefault(); go('overview'); });
  window.addEventListener('popstate', () => go(location.hash.slice(1) || 'overview', false));
  $('#mobile-menu').addEventListener('click', () => $('#sidebar').classList.toggle('open'));
  document.addEventListener('click', event => {
    if (window.innerWidth <= 680 && $('#sidebar').classList.contains('open') && !$('#sidebar').contains(event.target) && !$('#mobile-menu').contains(event.target)) $('#sidebar').classList.remove('open');
  });
}

async function loadHealth() {
  try {
    const data = await api('/api/health');
    const ready = data.engine && data.parser;
    $('#engine-dot').className = `status-dot ${ready ? 'ready' : data.compiler ? '' : 'offline'}`;
    $('#engine-copy').textContent = ready ? 'Engine and netlist inspector ready.' : data.compiler ? 'Build the C++ engine to get started.' : 'Install g++ to compile the C++ engine.';
    $('#build-engine').textContent = ready ? 'Rebuild / refresh engine' : 'Build engine';
    if (data.active_job) { state.activeJobId = data.active_job.id; showJobPanel(data.active_job); pollJob(); }
  } catch (error) { $('#engine-copy').textContent = 'Local service is unavailable.'; toast(error.message, 'error'); }
}

async function loadOverview() {
  try {
    const data = await api('/api/overview'); state.overview = data; state.circuits = data.benchmarks || [];
    $('#nav-circuit-count').textContent = state.circuits.filter(item => item.kind === 'ISCAS85 benchmark').length;
    $('#nav-report-count').textContent = data.totals.reports;
    renderMetrics(data.totals); renderCoverage(data.benchmarks); renderRecent(data.recent_reports); renderCircuitOptions();
    renderCircuitCards(); updateSelectedCircuit(); renderReportsTable();
  } catch (error) { toast(error.message, 'error'); }
}

function renderMetrics(totals) {
  const metrics = [
    {label:'ISCAS85 circuits', value:fmt(totals.benchmarks), foot:'Built-in benchmark set', icon:'▦'},
    {label:'Reference reports', value:fmt(totals.reports), foot:'TXT + JSON analysis records', icon:'▤'},
    {label:'Faults evaluated', value:fmt(totals.faults), foot:`${fmt(totals.detected)} detected in selected baselines`, icon:'⌁'},
    {label:'Average test coverage', value:`${Number(totals.coverage_average || 0).toFixed(2)}%`, foot:'Across available benchmark baselines', icon:'◔'},
  ];
  $('#overview-metrics').innerHTML = metrics.map(item => `<article class="metric-card"><div class="metric-top"><span>${esc(item.label)}</span><span class="metric-icon">${item.icon}</span></div><div class="metric-value">${item.value}</div><div class="metric-foot">${esc(item.foot)}</div></article>`).join('');
}

function renderCoverage(circuits) {
  const list = circuits.filter(item => item.kind === 'ISCAS85 benchmark');
  if (!list.length) { $('#coverage-list').innerHTML = '<div class="empty-inline">No benchmark reports are available yet.</div>'; return; }
  $('#coverage-list').innerHTML = list.map(item => {
    const metrics = item.report?.metrics; const coverage = cleanMetric(metrics?.TC); const detected = Number(metrics?.detected || 0); const total = Number(metrics?.total || 0);
    return `<div class="coverage-row"><span class="coverage-name">${esc(item.name)}</span><div class="bar-track" title="${coverage.toFixed(2)}%"><div class="bar-fill" style="width:${Math.min(coverage,100)}%"></div></div><span class="coverage-number">${metrics ? coverage.toFixed(2)+'%' : 'No report'}</span><span class="coverage-count">${metrics ? `${fmt(detected)} / ${fmt(total)}` : 'Run analysis'}</span></div>`;
  }).join('');
}

function renderRecent(reports) {
  if (!reports?.length) { $('#recent-reports').innerHTML = '<div class="empty-inline">No reports found.</div>'; return; }
  $('#recent-reports').innerHTML = reports.slice(0,6).map(item => `<button class="recent-item" data-report-id="${esc(item.id)}" type="button"><span class="recent-file-icon">▤</span><span><span class="recent-name">${esc(item.circuit)} · ${esc(item.collapse)} collapse</span><span class="recent-detail">${esc(shortDate(item.modified))} · ${fmt(item.metrics?.total)} faults</span></span><span class="recent-coverage">${esc(pct(item.metrics?.TC))}</span></button>`).join('');
  $$('.recent-item').forEach(button => button.addEventListener('click', () => openReport(button.dataset.reportId)));
}

function renderCircuitOptions() {
  const select = $('#analysis-circuit'); const old = select.value;
  const builtins = state.circuits.filter(item => item.kind === 'ISCAS85 benchmark');
  const custom = state.circuits.filter(item => item.kind === 'Custom circuit');
  select.innerHTML = '<option value="">Choose a circuit…</option>' +
    `<optgroup label="ISCAS85 benchmarks">${builtins.map(item => `<option value="${esc(item.id)}">${esc(item.name)} · ${fmt(item.bytes)} bytes</option>`).join('')}</optgroup>` +
    (custom.length ? `<optgroup label="My circuits">${custom.map(item => `<option value="${esc(item.id)}">${esc(item.name)} · custom</option>`).join('')}</optgroup>` : '');
  if (old && state.circuits.some(item => item.id === old)) select.value = old;
  else if (!old && builtins.some(item => item.name === 'c17')) select.value = builtins.find(item => item.name === 'c17').id;
  updateSelectedCircuit();
}

function circuitStats(item) {
  const summary = item?.report?.summary || {};
  return {pi:summary.primary_inputs, po:summary.primary_outputs, gates:summary.gates};
}

function updateSelectedCircuit() {
  const id = $('#analysis-circuit').value; const item = state.circuits.find(circuit => circuit.id === id);
  $('#selected-circuit-name').textContent = item?.name || 'Choose a circuit';
  $('#selected-circuit-desc').textContent = item ? `${item.kind} · ${item.filename}` : 'Circuit dimensions and the latest saved coverage will appear here.';
  const stats = circuitStats(item);
  $('#selected-circuit-stats').innerHTML = `<span>PI <b>${stats.pi == null ? '—' : fmt(stats.pi)}</b></span><span>PO <b>${stats.po == null ? '—' : fmt(stats.po)}</b></span><span>Gates <b>${stats.gates == null ? '—' : fmt(stats.gates)}</b></span>`;
  const report = item?.report;
  $('#selected-coverage').hidden = !report;
  if (report) $('#selected-coverage').innerHTML = `Latest saved test coverage <b>${esc(pct(report.metrics?.TC))}</b><br><span class="muted">${fmt(report.metrics?.detected)} detected · ${fmt(report.metrics?.aborted)} aborted</span>`;
}

function renderCircuitCards() {
  const needle = ($('#circuit-search')?.value || '').trim().toLowerCase();
  const items = state.circuits.filter(item => !needle || item.name.toLowerCase().includes(needle) || item.id.toLowerCase().includes(needle));
  $('#library-count').textContent = `${items.length} circuit${items.length === 1 ? '' : 's'}`;
  if (!items.length) { $('#circuit-grid').innerHTML = '<div class="empty-state">No circuit matches your search.</div>'; return; }
  $('#circuit-grid').innerHTML = items.map(item => {
    const stats = circuitStats(item), metrics = item.report?.metrics, coverage = cleanMetric(metrics?.TC);
    return `<article class="panel circuit-card"><div class="circuit-card-top"><span class="circuit-symbol">▦</span><span class="tag ${item.kind === 'Custom circuit' ? 'tag-custom' : ''}">${esc(item.kind)}</span></div><h3>${esc(item.name)}</h3><div class="path-name" title="${esc(item.id)}">${esc(item.id)}</div><div class="circuit-stats"><div>PI<b>${stats.pi == null ? '—' : fmt(stats.pi)}</b></div><div>PO<b>${stats.po == null ? '—' : fmt(stats.po)}</b></div><div>Gates<b>${stats.gates == null ? '—' : fmt(stats.gates)}</b></div></div><div class="circuit-coverage"><span>Latest test coverage</span>${metrics ? `<b>${coverage.toFixed(2)}%</b>` : '<span class="coverage-empty">Not analyzed</span>'}</div><div class="circuit-actions"><button class="button button-secondary button-small" data-validate-id="${esc(item.id)}">Check</button><button class="button button-primary button-small" data-run-id="${esc(item.id)}">Analyze</button></div></article>`;
  }).join('');
  $$('[data-validate-id]').forEach(button => button.addEventListener('click', async () => { $('#analysis-circuit').value = button.dataset.validateId; updateSelectedCircuit(); go('analyze'); await validateSelected(); }));
  $$('[data-run-id]').forEach(button => button.addEventListener('click', () => { $('#analysis-circuit').value = button.dataset.runId; updateSelectedCircuit(); go('analyze'); $('#run-selected').focus(); }));
}

async function refreshCircuits() {
  const data = await api('/api/benchmarks'); state.circuits = data.benchmarks || [];
  renderCircuitOptions(); renderCircuitCards(); updateSelectedCircuit();
}

async function validateSelected() {
  const id = $('#analysis-circuit').value;
  if (!id) { toast('Choose a circuit before validating it.', 'error'); return; }
  const button = $('#validate-circuit'); button.disabled = true; button.textContent = 'Checking…';
  const box = $('#validation-result'); box.hidden = false; box.className = 'validation-result'; box.textContent = 'Checking BENCH syntax and connectivity…';
  try {
    const result = await api('/api/validate', {method:'POST',body:JSON.stringify({circuit_id:id})});
    box.className = `validation-result ${result.valid?'valid':'invalid'}`;
    if (result.valid) {
      const s = result.summary || {}; const types = Object.entries(s.gate_types || {}).map(([name,count]) => `${name} ${fmt(count)}`).join(' · ');
      box.innerHTML = `<strong>✓ Netlist is valid</strong><div class="validation-stats"><span>${fmt(s.primary_inputs)} primary inputs</span><span>${fmt(s.primary_outputs)} outputs</span><span>${fmt(s.gates)} gates</span><span>${fmt(s.nets)} nets</span><span>${fmt(s.levels)} levels</span></div><div class="muted">${esc(types)}</div>`;
      $('#selected-circuit-stats').innerHTML = `<span>PI <b>${fmt(s.primary_inputs)}</b></span><span>PO <b>${fmt(s.primary_outputs)}</b></span><span>Gates <b>${fmt(s.gates)}</b></span>`;
      toast(`${state.circuits.find(item=>item.id===id)?.name || 'Circuit'} passed validation.`, 'success');
    } else box.innerHTML = `<strong>Netlist needs attention · exit ${result.exit_code}</strong><pre>${esc((result.diagnostics || ['Unknown parser error']).join('\n'))}</pre>`;
  } catch (error) { box.className = 'validation-result invalid'; box.textContent = error.message; }
  finally { button.disabled = false; button.textContent = 'Validate netlist'; }
}

async function uploadCircuit(file) {
  if (!file) return;
  if (file.size > 10 * 1024 * 1024) { toast('The file is larger than the 10 MB limit.', 'error'); return; }
  if (!file.name.toLowerCase().endsWith('.bench')) { toast('Choose a file with the .bench extension.', 'error'); return; }
  try {
    const content = await file.text();
    const result = await api('/api/upload', {method:'POST',body:JSON.stringify({filename:file.name,content})});
    await refreshCircuits(); $('#analysis-circuit').value = result.circuit_id; updateSelectedCircuit();
    toast(result.message, 'success'); await validateSelected();
  } catch (error) { toast(error.message, 'error'); }
}

function analysisOptions() {
  return {collapse:$('#opt-collapse').value,random_patterns:$('#opt-random').value,backtrack_limit:$('#opt-backtrack').value,
    time_limit:$('#opt-time').value,seed:$('#opt-seed').value,x_fill:$('#opt-xfill').value,no_drop:$('#opt-nodrop').checked};
}

async function startRun(ids) {
  if (!ids?.length || ids.some(id => !id)) { toast('Choose a circuit before starting the analysis.', 'error'); return; }
  const buttons = [$('#run-selected'),$('#run-all')]; buttons.forEach(button => button.disabled = true);
  try {
    const result = await api('/api/run',{method:'POST',body:JSON.stringify({circuit_ids:ids,options:analysisOptions()})});
    state.activeJobId = result.job_id; go('analyze'); showJobPanel({id:result.job_id,status:'queued',circuit_ids:ids,progress:{completed:0,total:ids.length,current:null},results:[],log:''});
    $('#job-panel').scrollIntoView({behavior:'smooth',block:'start'}); pollJob();
  } catch (error) { toast(error.message,'error'); }
  finally { buttons.forEach(button => button.disabled = false); }
}

function showJobPanel(job) {
  $('#job-panel').hidden = false;
  const count = job.circuit_ids?.length || job.progress?.total || 1;
  $('#job-title').textContent = count > 1 ? `Batch analysis · ${fmt(count)} circuits` : `Analysis · ${job.circuit_ids?.[0]?.split('/').pop()?.replace(/\.bench$/i,'') || 'circuit'}`;
  renderJob(job);
}

function renderJob(job) {
  const status = job.status || 'queued'; const badge = $('#job-status'); badge.textContent = status.replaceAll('_',' '); badge.className = `job-status ${status}`;
  const progress = job.progress || {completed:0,total:1}; const percent = progress.total ? Math.min(100,progress.completed/progress.total*100) : 0;
  const bar = $('#job-progress-bar'); bar.style.width = `${percent}%`; bar.classList.toggle('indeterminate', status === 'running' && percent < 100);
  $('#job-progress-copy').textContent = progress.current ? `Circuit ${fmt(progress.completed+1)} of ${fmt(progress.total)} · ${progress.current} is running` : `${fmt(progress.completed)} of ${fmt(progress.total)} circuits complete`;
  $('#job-elapsed').textContent = job.started_at ? `Started ${shortDate(job.started_at)}` : '';
  $('#job-log').textContent = job.log || 'Waiting for process output…';
  const done = !['queued','running'].includes(status); $('#cancel-job').hidden = done; $('#open-job-reports').hidden = !done || !(job.results || []).some(result => result.report_id);
  $('#job-results').innerHTML = (job.results || []).map(result => `<div class="job-result-row"><strong>${esc(result.circuit)}</strong>${result.status==='completed'?`<span class="job-result-metric">TC ${esc(pct(result.metrics?.TC))} · ${fmt(result.metrics?.detected)} / ${fmt(result.metrics?.total)} detected</span>`:`<span class="${result.status==='failed'?'status-aborted':''}">${esc(result.error || result.status)}</span>`}</div>`).join('');
}

async function pollJob() {
  clearTimeout(state.jobTimer); if (!state.activeJobId) return;
  try {
    const job = await api(`/api/jobs/${encodeURIComponent(state.activeJobId)}`); showJobPanel(job);
    if (['queued','running'].includes(job.status)) state.jobTimer = setTimeout(pollJob,850);
    else {
      state.activeJobId = null; await loadOverview(); await loadReports();
      toast(job.status === 'completed' ? 'Analysis finished. Reports are ready to inspect.' : `Analysis ${job.status.replaceAll('_',' ')}. See the engine output for details.`, job.status === 'completed' ? 'success' : '');
    }
  } catch (error) { toast(error.message,'error'); }
}

async function cancelJob() {
  if (!state.activeJobId) return;
  try { await api(`/api/jobs/${encodeURIComponent(state.activeJobId)}/cancel`,{method:'POST',body:'{}'}); toast('Cancellation requested.'); }
  catch (error) { toast(error.message,'error'); }
}

async function loadReports() {
  try { const data = await api('/api/reports'); state.reports = data.reports || []; renderReportsTable(); $('#nav-report-count').textContent = state.reports.length; }
  catch (error) { toast(error.message,'error'); }
}

function renderReportsTable() {
  const query = ($('#report-search')?.value || '').trim().toLowerCase(); const filter = $('#report-filter')?.value || 'all';
  const reports = state.reports.filter(item => (filter==='all' || item.collapse===filter) && (!query || item.circuit.toLowerCase().includes(query) || item.id.toLowerCase().includes(query)));
  $('#report-count').textContent = `${reports.length} report${reports.length===1?'':'s'}`;
  if (!reports.length) { $('#report-table-body').innerHTML = '<tr><td colspan="8" class="empty-inline">No reports match. Run an analysis or change the filters.</td></tr>'; return; }
  $('#report-table-body').innerHTML = reports.map(item => `<tr><td><div class="table-circuit">${esc(item.circuit)}</div><div class="table-file">${esc(item.id)}</div></td><td><span class="collapse-badge ${item.collapse==='none'?'none':''}">${item.collapse==='none'?'None':'Structural'}</span></td><td>${fmt(item.metrics?.detected)}</td><td>${fmt(item.metrics?.undetectable)}</td><td>${fmt(item.metrics?.aborted)}</td><td><span class="coverage-pill">${esc(pct(item.metrics?.TC))}</span></td><td>${esc(shortDate(item.modified))}</td><td><button class="button button-secondary button-small" data-open-report="${esc(item.id)}">Open</button></td></tr>`).join('');
  $$('[data-open-report]').forEach(button => button.addEventListener('click', () => openReport(button.dataset.openReport)));
}

async function openReport(id) {
  go('reports'); $('#report-list-view').hidden = true; $('#report-detail-view').hidden = false; $('#report-detail-view').innerHTML = '<div class="panel empty-inline">Loading report details…</div>';
  try { state.currentReport = await api(`/api/report?id=${encodeURIComponent(id)}`); state.faultPage = 0; state.faultFilter='all'; state.faultQuery=''; state.showAllPatterns=false; renderReportDetail(); }
  catch (error) { $('#report-detail-view').innerHTML = `<div class="panel no-data">${esc(error.message)}</div><button class="button button-secondary" id="back-reports">← All reports</button>`; $('#back-reports').addEventListener('click',showReportList); }
}

function showReportList() { $('#report-detail-view').hidden = true; $('#report-list-view').hidden = false; state.currentReport=null; }

// Old runs recorded the fault status and line ID, but not the detecting vector.
function documentText(report) {
  if (report.text?.startsWith('====')) return report.text;
  const { summary = {}, faults = {}, fault_results: rows = [], patterns_after_compaction: vectors = [] } = report.data;
  const saved = Object.fromEntries((report.text || '').split(/\r?\n/).flatMap(line => {
    const match = /^([^:]+?)\s+: (.*)$/.exec(line);
    return match ? [[match[1].trim(), match[2]]] : [];
  }));
  const rule = '='.repeat(56);
  const lines = [rule, '  FaTA-G Fault Analysis Report'];
  function fields(width, items) {
    for (const [label, value] of items) lines.push(`   ${label.padEnd(width)} : ${value ?? 'N/A'}`);
  }
  fields(7, [['Netlist', summary.circuit?.split(/[\\/]/).pop() || report.name], ['Date', saved.Date]]);
  lines.push(rule, '', '1. CIRCUIT STATISTICS');
  fields(18, [['Primary inputs', summary.primary_inputs], ['Primary outputs', summary.primary_outputs],
    ['Gates', summary.gates], ['Gate types', saved['Gate types']], ['Nets', summary.nets],
    ['Lines', summary.lines], ['Levels (max depth)', saved['Levels (max depth)']]]);
  const saCounts = {SA0: 0, SA1: 0}, saHits = {SA0: 0, SA1: 0};
  for (const row of rows) {
    saCounts[row.stuck_at]++;
    if (row.status === 'DETECTED') saHits[row.stuck_at]++;
  }
  const collapsed = summary.collapse === 'structural';
  lines.push('', '2. FAULT LIST');
  fields(20, [['Uncollapsed faults', summary.lines == null ? null : 2 * summary.lines],
    ['Uncollapsed SA0', summary.lines], ['Uncollapsed SA1', summary.lines],
    ['Collapsing method', collapsed ? 'equivalence' : summary.collapse], ['Collapsed faults', faults.total],
    ['Collapsed SA0', saCounts.SA0], ['Collapsed SA1', saCounts.SA1],
    ['Evaluated list', collapsed ? 'collapsed' : 'uncollapsed']]);
  lines.push('', '3. TEST PATTERN GENERATION');
  fields(28, [['Algorithm', 'Random patterns + PODEM-style guided search'], ['Seed', summary.seed],
    ['Backtrack limit', summary.backtrack_limit], ['Time limit (s)', saved['Time limit (s)']],
    ['Patterns (before compaction)', report.data.patterns_before_compaction], ['Patterns (after compaction)', vectors.length],
    ['Faults detected', faults.detected], ['Undetectable', faults.undetectable], ['Aborted', faults.aborted],
    ['CPU time (s)', saved['CPU time (s)']]]);
  const percent = (hits, total) => total ? (Math.round(hits * 10000 / total) / 100).toFixed(2) + '%' : 'N/A';
  function breakdown(key, prefix = '') {
    const groups = new Map();
    for (const row of report.data.coverage_by_driver_and_level || []) {
      const group = groups.get(row[key]) || { hits: 0, total: 0 };
      group.hits += row.metrics.detected;
      group.total += row.metrics.total;
      groups.set(row[key], group);
    }
    return [...groups.keys()].sort((a,b) => typeof a === 'number' ? a-b : a.localeCompare(b))
      .map(id => `${prefix}${id}:${percent(groups.get(id).hits, groups.get(id).total)}`).join(' ') || 'N/A';
  }
  lines.push('', '4. FAULT COVERAGE ANALYSIS');
  fields(24, [['Fault coverage (FC)', faults.FC], ['Test coverage (TC)', faults.TC], ['ATPG effectiveness (AE)', faults.AE],
    ['SA0 fault coverage', percent(saHits.SA0, saCounts.SA0)], ['SA1 fault coverage', percent(saHits.SA1, saCounts.SA1)],
    ['Coverage by driver type', breakdown('driver_type')], ['Coverage by level', breakdown('level', 'L')]]);
  lines.push('', '5. DETECTION TABLE (first detecting vector)', '   Fault id | Line       | Type | Status       | Detecting vector(s)');
  const id = (prefix, index) => prefix + String(index + 1).padStart(3, '0');
  rows.forEach((row, i) => {
    const first = row.first_detecting_vector;
    const vector = Number.isInteger(first) && first >= 1 && first <= vectors.length
      ? id('v', first - 1) : 'Not recorded';
    const witness = row.status === 'DETECTED' ? vector : '—';
    lines.push(`   ${id('F', i).padEnd(8)} | ${String(row.line_id).padEnd(10)} | ${row.stuck_at.padEnd(4)} | ${row.status.padEnd(12)} | ${witness}`);
  });
  lines.push('', 'APPENDIX A: TEST VECTORS');
  vectors.forEach((vector, i) => lines.push(`   ${id('v', i)} ${vector}`));
  return lines.join('\n') + '\n';
}

function renderReportDetail() {
  const report = state.currentReport, data=report.data, summary=data.summary||{}, faults=data.faults||{}, rows=data.fault_results||[], patterns=data.patterns_after_compaction||[];
  const coverage = cleanMetric(faults.TC), reportText = documentText(report);
  $('#report-detail-view').innerHTML = `<div class="detail-head"><button class="back-button" id="back-reports" aria-label="Back to reports">←</button><div><h2>${esc(PathName(summary.circuit)||report.name)}</h2><p>${esc(report.id)} · ${esc(summary.collapse||'unknown')} collapse · seed ${esc(summary.seed??'—')}</p></div><div class="detail-actions"><button class="button button-secondary button-small" id="print-report">Print</button><button class="button button-secondary button-small" id="download-report-text">↓ TXT report</button><a class="button button-primary button-small" href="/api/download?id=${encodeURIComponent(report.id)}&format=json">↓ JSON data</a></div></div>
    <div class="report-switches" role="group" aria-label="Report views">
      <button type="button" class="button button-secondary" aria-controls="report-document" aria-expanded="true">Circuit report</button>
      <button type="button" class="button button-secondary" aria-controls="report-analysis" aria-expanded="false">Analysis details</button>
    </div>
    <div class="report-views">
    <article id="report-document" class="report-paper" aria-label="Circuit report"><pre></pre></article>
    <section id="report-analysis" class="report-inspector" aria-label="Analysis details" hidden>
    <div class="report-kpis"><article class="panel report-kpi"><span>Test coverage</span><strong>${coverage.toFixed(2)}%</strong><small>TC · detected / (total − undetectable)</small></article><article class="panel report-kpi"><span>Faults detected</span><strong>${fmt(faults.detected)}</strong><small>of ${fmt(faults.total)} evaluated</small></article><article class="panel report-kpi"><span>Undetectable</span><strong>${fmt(faults.undetectable)}</strong><small>Proven by the search</small></article><article class="panel report-kpi"><span>Aborted</span><strong>${fmt(faults.aborted)}</strong><small>Unresolved within the budgets</small></article><article class="panel report-kpi"><span>Pattern compaction</span><strong>${fmt(data.patterns_before_compaction)} → ${fmt(patterns.length)}</strong><small>Before → after</small></article></div>
    <div class="detail-grid"><section class="panel detail-panel"><h3>Circuit dimensions</h3><div class="dimension-chips"><span class="dimension-chip"><b>${fmt(summary.primary_inputs)}</b><small>Primary inputs</small></span><span class="dimension-chip"><b>${fmt(summary.primary_outputs)}</b><small>Primary outputs</small></span><span class="dimension-chip"><b>${fmt(summary.gates)}</b><small>Logic gates</small></span><span class="dimension-chip"><b>${fmt(summary.nets)}</b><small>Nets</small></span><span class="dimension-chip"><b>${fmt(summary.lines)}</b><small>Lines</small></span><span class="dimension-chip"><b>${fmt(summary.random_patterns_used)}</b><small>Random patterns</small></span></div><div class="dimension-chips settings-chips"><span class="dimension-chip"><b>${fmt(summary.random_pattern_count)}</b><small>Random budget</small></span><span class="dimension-chip"><b>${fmt(summary.backtrack_limit)}</b><small>Backtracks / fault</small></span><span class="dimension-chip"><b>${esc(summary.collapse||'—')}</b><small>Collapse mode</small></span><span class="dimension-chip"><b>${esc(summary.seed??'—')}</b><small>Random seed</small></span></div></section><section class="panel detail-panel"><h3>Coverage by gate and level</h3><div class="coverage-groups">${renderGroups(data.coverage_by_driver_and_level||[])}</div></section></div>
    <section class="panel detail-panel"><div class="detail-tabs"><button class="active" data-detail-tab="patterns">Compacted patterns <span>(${fmt(patterns.length)})</span></button><button data-detail-tab="faults">Fault results <span>(${fmt(rows.length)})</span></button></div><div id="patterns-pane">${renderPatterns(patterns)}</div><div id="faults-pane" hidden><div class="fault-toolbar"><input id="fault-search" type="search" placeholder="Search line or SA value…" value="${esc(state.faultQuery)}"><select id="fault-status"><option value="all">All statuses</option><option value="DETECTED">Detected</option><option value="UNDETECTABLE">Undetectable</option><option value="ABORTED">Aborted</option></select><span id="fault-count"></span></div><div class="table-wrap"><table class="fault-table"><thead><tr><th>LINE ID</th><th>STUCK AT</th><th>STATUS</th><th>BACKTRACKS</th></tr></thead><tbody id="fault-table-body"></tbody></table></div><div class="pager"><span id="fault-page-label"></span><button id="fault-prev" aria-label="Previous page">‹</button><button id="fault-next" aria-label="Next page">›</button></div></div></section>
    </section></div>`;
  $('.report-paper pre').textContent = reportText;
  for (const button of $$('.report-switches button')) {
    const panel = document.getElementById(button.getAttribute('aria-controls'));
    button.addEventListener('click', () => {
      panel.hidden = !panel.hidden;
      button.setAttribute('aria-expanded', String(!panel.hidden));
    });
  }
  $('#print-report').addEventListener('click', () => window.print());
  $('#download-report-text').addEventListener('click', () => {
    const link = document.createElement('a');
    const url = URL.createObjectURL(new Blob([reportText], {type:'text/plain;charset=utf-8'}));
    link.href = url;
    link.download = report.name + '.txt';
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  });
  $('#back-reports').addEventListener('click',showReportList);
  $$('[data-detail-tab]').forEach(button=>button.addEventListener('click',()=>switchDetailTab(button.dataset.detailTab)));
  $('#fault-status').value=state.faultFilter;
  $('#fault-search').addEventListener('input',event=>{state.faultQuery=event.target.value;state.faultPage=0;renderFaultPage();});
  $('#fault-status').addEventListener('change',event=>{state.faultFilter=event.target.value;state.faultPage=0;renderFaultPage();});
  $('#fault-prev').addEventListener('click',()=>{state.faultPage=Math.max(0,state.faultPage-1);renderFaultPage();});
  $('#fault-next').addEventListener('click',()=>{state.faultPage++;renderFaultPage();});
  const patBtn=$('[data-copy-patterns]'); if(patBtn)patBtn.addEventListener('click',copyPatterns);
  const more = $('[data-pattern-more]');
  if (more) more.addEventListener('click', () => {
    state.showAllPatterns = true;
    $('#patterns-pane').innerHTML = renderPatterns(patterns);
    $('[data-copy-patterns]').addEventListener('click', copyPatterns);
  });
}

function PathName(value) { return String(value||'Circuit').split(/[\\/]/).pop().replace(/\.bench$/i,''); }

function renderGroups(groups) {
  if(!groups.length)return '<div class="no-data">No coverage groups were recorded.</div>';
  return groups.map(group=>{const m=group.metrics||{}, val=cleanMetric(m.TC);return `<div class="group-row"><div class="group-label"><span>${esc(group.driver_type)} · L${fmt(group.level)}</span><b>${val.toFixed(1)}%</b></div><div class="mini-track"><span style="width:${Math.min(val,100)}%"></span></div></div>`;}).join('');
}

function renderPatterns(patterns) {
  if(!patterns.length)return '<div class="no-data">This report has no compacted patterns.</div>';
  const shown=state.showAllPatterns?patterns:patterns.slice(0,160);
  return `<div class="pattern-list">${shown.map((pattern,index)=>`<span class="pattern-chip" title="Pattern ${index+1}">${esc(pattern)}</span>`).join('')}</div><div class="job-footer"><span class="muted">Showing ${fmt(shown.length)} of ${fmt(patterns.length)} patterns.${patterns.length>shown.length?' Download JSON to access every vector.':''}</span><button class="button button-secondary button-small" data-copy-patterns>Copy visible patterns</button>${patterns.length>shown.length?'<button class="button button-secondary button-small" data-pattern-more>Show all patterns</button>':''}</div>`;
}

function switchDetailTab(tab) {
  $$('[data-detail-tab]').forEach(button=>button.classList.toggle('active',button.dataset.detailTab===tab));
  $('#patterns-pane').hidden=tab!=='patterns';$('#faults-pane').hidden=tab!=='faults';
  if(tab==='faults')renderFaultPage();
}

function renderFaultPage() {
  const all=state.currentReport?.data?.fault_results||[]; const query=state.faultQuery.trim().toLowerCase();
  const filtered=all.filter(row=>(state.faultFilter==='all'||row.status===state.faultFilter)&&(!query||String(row.line_id).includes(query)||String(row.stuck_at).toLowerCase().includes(query)));
  const pageSize=100,pages=Math.max(1,Math.ceil(filtered.length/pageSize));state.faultPage=Math.min(state.faultPage,pages-1);
  const slice=filtered.slice(state.faultPage*pageSize,(state.faultPage+1)*pageSize);
  $('#fault-table-body').innerHTML=slice.length?slice.map(row=>`<tr><td>${fmt(row.line_id)}</td><td>${esc(row.stuck_at)}</td><td><span class="status-tag status-${String(row.status).toLowerCase()}">${esc(row.status)}</span></td><td>${fmt(row.backtracks)}</td></tr>`).join(''):'<tr><td colspan="4" class="no-data">No fault matches these filters.</td></tr>';
  $('#fault-count').textContent=`${fmt(filtered.length)} matching faults`;$('#fault-page-label').textContent=`Page ${state.faultPage+1} of ${pages}`;$('#fault-prev').disabled=state.faultPage===0;$('#fault-next').disabled=state.faultPage>=pages-1;
}

async function copyPatterns() {
  const patterns=state.currentReport?.data?.patterns_after_compaction||[];const text=(state.showAllPatterns?patterns:patterns.slice(0,160)).join('\n');
  try{await navigator.clipboard.writeText(text);toast('Pattern vectors copied to the clipboard.','success');}catch{toast('Clipboard access is unavailable in this browser.','error');}
}

async function buildEngine() {
  const button=$('#build-engine'), old=button.textContent;button.disabled=true;button.textContent='Building…';$('#engine-copy').textContent='Compiling the C++ analysis engine…';
  try { const result=await api('/api/build',{method:'POST',body:'{}'});$('#engine-copy').textContent=result.message;$('#engine-dot').className='status-dot ready';button.textContent='Rebuild / refresh engine';toast(result.message,'success'); }
  catch(error){$('#engine-copy').textContent=error.message;toast(error.message,'error');button.textContent=old;}
  finally{button.disabled=false;}
}

function wireControls() {
  $('#build-engine').addEventListener('click',buildEngine);
  $('#refresh-overview').addEventListener('click',async()=>{await loadOverview();await loadHealth();toast('Project data refreshed.','success');});
  $('#refresh-reports').addEventListener('click',async()=>{await loadReports();toast('Report index refreshed.','success');});
  $('#analysis-circuit').addEventListener('change',updateSelectedCircuit);
  $('#validate-circuit').addEventListener('click',validateSelected);
  $('#run-selected').addEventListener('click',()=>startRun([$('#analysis-circuit').value]));
  $('#run-all').addEventListener('click',()=>{const ids=state.circuits.filter(item=>item.kind==='ISCAS85 benchmark').map(item=>item.id);if(!ids.length){toast('No built-in ISCAS85 benchmarks are available.','error');return;}if(confirm(`Run all ${ids.length} ISCAS85 circuits sequentially with the settings shown? Large circuits may take several minutes.`))startRun(ids);});
  $('#cancel-job').addEventListener('click',cancelJob);
  $('#open-job-reports').addEventListener('click',()=>{go('reports');showReportList();});
  $('#circuit-search').addEventListener('input',renderCircuitCards);
  $('#report-search').addEventListener('input',renderReportsTable);
  $('#report-filter').addEventListener('change',renderReportsTable);
  $('#browse-upload').addEventListener('click',()=>$('#bench-upload').click());
  $('#bench-upload').addEventListener('change',event=>uploadCircuit(event.target.files?.[0]));
  const drop=$('#upload-box');drop.addEventListener('dragover',event=>{event.preventDefault();drop.classList.add('dragging');});drop.addEventListener('dragleave',()=>drop.classList.remove('dragging'));drop.addEventListener('drop',event=>{event.preventDefault();drop.classList.remove('dragging');uploadCircuit(event.dataTransfer.files?.[0]);});
  $('#reset-settings').addEventListener('click',()=>{ $('#opt-collapse').value='structural';$('#opt-random').value=4096;$('#opt-backtrack').value=10000;$('#opt-time').value=120;$('#opt-seed').value=7;$('#opt-xfill').value='random';$('#opt-nodrop').checked=false;toast('Analysis settings restored to the recommended defaults.','success'); });
  $('#use-c17').addEventListener('click',()=>{const item=state.circuits.find(circuit=>circuit.name==='c17');if(item)$('#analysis-circuit').value=item.id;$('#opt-collapse').value='none';$('#opt-random').value=0;$('#opt-backtrack').value=5000;$('#opt-time').value=60;$('#opt-seed').value=7;$('#opt-xfill').value='zero';updateSelectedCircuit();toast('Repeatable c17 settings loaded.','success');});
}

async function boot() {
  bindNavigation();wireControls();
  const hash=location.hash.slice(1);if(hash)go(hash,false);else history.replaceState(null,'','#overview');
  await Promise.all([loadHealth(),loadOverview(),loadReports()]);
}

boot();
