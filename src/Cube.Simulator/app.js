// Bluebox Cube simulator — renders a device twin (contracts/cube-state.schema.json) the way the
// firmware will, and emits the same device-to-cloud events. No framework, no build step.
'use strict';

const EXAMPLES = ['tier-mcp-only', 'tier-mcp-dynatrace', 'incident', 'paused', 'bluebox-error', 'agents'];
const EXAMPLES_PATH = '../../contracts/examples/';
const HOLD_MS = 1500;

// Screen set v2 (docs/design/system): Environment only while Dynatrace is connected, so Findings leads otherwise.
const BLUEBOX = ['environment', 'findings', 'investigations'];
const GITHUB = ['prs', 'issues'];
const AGENTS = ['agents']; // ADR 0007; only while the twin has sessions

const state = {
  twin: null,
  context: 'bluebox', // bluebox | github | agents
  index: 0,
  detail: null, // { kind: 'report' | 'merge' | 'issue', ...}
  awake: false,
  offline: false,
  onSide: false,
  sel: 0,
  hold: null,
};

const $ = (id) => document.getElementById(id);
const screen = $('screen');
const eventsEl = $('events');

// ---------- helpers --------------------------------------------------------------------------

const esc = (s) => String(s ?? '').replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

function age(iso, now = new Date()) {
  const ms = now - new Date(iso);
  const m = Math.round(ms / 60000);
  if (m < 1) return 'now';
  if (m < 60) return `${m} min`;
  const h = Math.round(m / 60);
  if (h < 48) return `${h} h`;
  return `${Math.round(h / 24)} d`;
}

const CHECK = (c = 'var(--green)') => `<svg width="22" height="22" viewBox="0 0 22 22" aria-hidden="true"><path d="M4 11.5 9 16 18 6" fill="none" stroke="${c}" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
const CROSS = `<svg width="20" height="20" viewBox="0 0 20 20" aria-hidden="true"><path d="M5 5 15 15M15 5 5 15" fill="none" stroke="var(--red)" stroke-width="2.8" stroke-linecap="round"/></svg>`;
const WARN = (c = 'var(--amber)') => `<svg width="22" height="20" viewBox="0 0 22 20" aria-hidden="true"><path d="M11 2 20.5 18h-19Z" fill="none" stroke="${c}" stroke-width="2.2" stroke-linejoin="round"/><path d="M11 8v4.5" stroke="${c}" stroke-width="2.2" stroke-linecap="round"/><circle cx="11" cy="15.3" r="1.3" fill="${c}"/></svg>`;
const DOC = (c = 'var(--blue)') => `<svg width="20" height="22" viewBox="0 0 20 22" aria-hidden="true"><rect x="3" y="2" width="14" height="18" rx="3" fill="none" stroke="${c}" stroke-width="2.2"/><path d="M7 8h6M7 12h6M7 16h4" stroke="${c}" stroke-width="2" stroke-linecap="round"/></svg>`;
const RING = `<svg width="18" height="18" viewBox="0 0 18 18" aria-hidden="true"><circle cx="9" cy="9" r="6.5" fill="none" stroke="var(--grey)" stroke-width="2.4" stroke-dasharray="3 3"/></svg>`;
const SPIN = '<span class="spin"></span>';

const pill = (text, cls) => `<span class="pill ${cls}">${esc(text)}</span>`;
const dots = (n, on) => `<div class="dots">${Array.from({ length: n }, (_, i) => `<span class="dot${i === on ? ' on' : ''}"></span>`).join('')}</div>`;
const hdr = (title, extra = '') => `<div class="hdr">${title}${extra}</div>`;
// Context screens name their context above the label: BLUEBOX or REPO (coding agents keep one header).
const ctxHdr = (tag, title, extra = '') => `<div class="ctxtag ${tag === 'REPO' ? 'repo' : ''}">${tag}</div>${hdr(title, extra)}`;
const bbHdr = (title, extra = '') => ctxHdr('BLUEBOX', title, extra);
const repoHdr = (title, extra = '') => ctxHdr('REPO', title, extra);
const foot = (text) => `<div class="foot">${text}</div>`;

function row(icon, title, sub, right = '', opts = {}) {
  const cls = ['row', opts.isNew ? 'new' : '', opts.sel ? 'sel' : ''].filter(Boolean).join(' ');
  // The first row's title may scroll (ticker, screen set v2); startTickers() keeps it only when it overflows.
  const t = opts.ticker ? `<span class="tickbox"><span class="strip"><span>${esc(title)}</span><span class="sep">•</span><span>${esc(title)}</span></span></span>` : esc(title);
  const subHtml = opts.subHtml ?? esc(sub);
  return `<div class="${cls}" data-i="${opts.i ?? ''}">${icon === null ? '' : `<span class="ic">${icon}</span>`}<span class="ttl">${t}<span class="sub">${subHtml}</span></span>${right}</div>`;
}

// 60 px/s, 1.5 s at rest before every loop, circular after a dim bullet; one ticker per screen.
const TICKER_PX_S = 60; const TICKER_REST_MS = 1500;
function startTickers() {
  for (const box of screen.querySelectorAll('.tickbox')) {
    const strip = box.firstElementChild; const first = strip.firstElementChild;
    if (first.offsetWidth <= box.clientWidth) { box.replaceWith(first.textContent); continue; }
    const d = strip.children[2].offsetLeft;
    const run = d * 1000 / TICKER_PX_S; const total = TICKER_REST_MS + run;
    strip.animate([{ transform: 'translateX(0)', offset: 0 }, { transform: 'translateX(0)', offset: TICKER_REST_MS / total }, { transform: `translateX(-${d}px)`, offset: 1 }], { duration: total, iterations: Infinity });
  }
}

// The source could not deliver: "–", never "0" (ADR 0005), the reason, and how old the last data is.
function unavailable(reason, asOf, source = 'the source') {
  const title = { dynatrace_not_connected: 'Needs Dynatrace', source_error: `Can’t reach ${esc(source)}` }[reason] ?? 'Not available';
  const why = { dynatrace_not_connected: 'Connect Dynatrace to see this.', source_error: 'Source error, the cloud keeps trying' }[reason] ?? 'Not available from the connected sources.';
  return `<div class="empty"><div class="big muted">–</div><div class="line">${title}</div><div class="counts">${why}</div>${asOf ? `<div class="fresh">last data ${esc(fresh(asOf))}</div>` : ''}</div>`;
}

// The source answered and there is nothing: "0", a short line, what is counted, how fresh the answer is.
function emptyState(line, counts, okAt) {
  return `<div class="empty"><div class="big">0</div><div class="line">${esc(line)}</div><div class="counts">${esc(counts)}</div>${okAt ? `<div class="fresh">updated ${esc(fresh(okAt))}</div>` : ''}</div>`;
}

const fresh = (iso) => { const a = age(iso); return a === 'now' ? 'just now' : `${a} ago`; };
const dtConnected = (t) => (t.sources?.dynatrace?.status ?? 'not_connected') !== 'not_connected';

function arc(r, frac, color, width = 14, dash = true) {
  const c = 2 * Math.PI * r;
  return `<circle cx="233" cy="233" r="${r}" fill="none" stroke="${color}" stroke-width="${width}" stroke-linecap="round" ${dash ? `stroke-dasharray="${(c * frac).toFixed(1)} ${c.toFixed(1)}"` : ''} transform="rotate(-90 233 233)"/>`;
}

function sparkline(points, color) {
  const w = 300; const h = 40;
  const d = points.map((p, i) => `${i === 0 ? 'M' : 'L'}${(i * w / (points.length - 1)).toFixed(1)} ${(h - p * (h - 4)).toFixed(1)}`).join(' ');
  return `<svg viewBox="0 0 ${w} ${h}" width="${w}" height="${h}" aria-hidden="true"><path d="${d} L${w} ${h} L0 ${h}Z" fill="#172E6E"/><path d="${d}" fill="none" stroke="${color}" stroke-width="2"/></svg>`;
}

const sevPill = (s) => s === 'high' || s === 'critical' ? pill(s.toUpperCase(), 'amber') : s === 'medium' ? pill('WARN', 'amber') : '';

// ---------- screens --------------------------------------------------------------------------

const screens = {
  investigations(t) {
    const s = t.investigations;
    const d = bbDots(t, 'investigations');
    if (s.state !== 'ok') return bbHdr('INVESTIGATIONS') + unavailable(s.reason, s.asOf ?? t.sources.bluebox.lastOkAt, 'Bluebox') + d;
    if (!s.items.length) return bbHdr('INVESTIGATIONS') + emptyState('No investigations', 'Counts Bluebox investigations of the last 30 days', t.sources.bluebox.lastOkAt) + d;
    const icon = (st) => st === 'investigating' ? SPIN : st === 'needs_you' ? WARN('var(--red)') : CHECK();
    const stPill = (st) => st === 'investigating' ? pill('Investigating', 'blue') : st === 'needs_you' ? pill('Needs you', 'red') : pill('Resolved', 'green');
    return bbHdr('INVESTIGATIONS', `<span class="cnt">${s.total} total</span>${s.new ? pill(`${s.new} new`, 'blue') : ''}`)
      + `<div class="list" style="top:104px">${s.items.map((i, k) => row(icon(i.status), i.title, `${i.entity ?? ''} · ${age(i.updatedAt)}`, stPill(i.status), { isNew: i.isNew, sel: k === state.sel, i: k, ticker: k === 0 })).join('')}</div>`
      + foot('tap → report · hold → ask') + d;
  },

  findings(t) {
    const s = t.findings;
    const d = bbDots(t, 'findings');
    const src = dtConnected(t) ? ['Dynatrace', t.sources.dynatrace] : ['Bluebox', t.sources.bluebox];
    if (s.state !== 'ok') return bbHdr('FINDINGS') + unavailable(s.reason, s.asOf ?? src[1].lastOkAt, src[0]) + d;
    if (!s.total) return bbHdr('FINDINGS') + emptyState('No findings', dtConnected(t) ? 'Counts open Dynatrace problems' : 'Counts open Bluebox investigations by severity', src[1].lastOkAt) + d;
    const basis = s.basis === 'investigations_by_severity' ? '<div class="foot" style="bottom:78px;color:var(--grey);font-size:12px">from open investigations · connect Dynatrace for findings</div>' : '';
    // Screen set v2: rows of title, then the category badge, age and entity (ADR 0019); featured first.
    const BADGE = { availability: ['AVAILABILITY', 'var(--red)', '#3A1820'], error: ['ERROR', 'var(--amber)', '#3A2E0A'], slowdown: ['SLOWDOWN'], resource: ['RESOURCE'], custom: ['CUSTOM'] };
    const badge = (c) => { if (!c) return ''; const [text, fg = '#C9CDD6', bg = '#1E2236'] = BADGE[c] ?? BADGE.custom; return `<span style="background:${bg};color:${fg};border-radius:5px;padding:0 6px;font-size:12px;font-weight:600;letter-spacing:.06em">${text}</span> `; };
    const rows = [s.featured, ...s.items.filter((i) => i.id !== s.featured?.id)].filter(Boolean).slice(0, 2);
    return bbHdr('FINDINGS', `<span class="cnt">${s.total}</span>${s.new ? pill(`${s.new} new`, 'blue') : ''}`)
      + `<div class="list" style="top:100px">${rows.map((i, k) => row(null, i.title, '', '', { ticker: k === 0, subHtml: `${badge(i.category)}${esc(age(i.startedAt))}${i.entity ? ` · ${esc(i.entity)}` : ''}` })).join('')}</div>`
      + (s.total > rows.length ? `<div class="foot" style="bottom:100px;color:var(--muted)">+${s.total - rows.length} more</div>` : '')
      + basis + (s.autoInvestigations ? `<div class="foot" style="bottom:56px;color:var(--green)">auto investigations: on</div>` : '') + d;
  },

  environment(t) {
    const e = t.environment;
    // Screen set v2 (ADR 0021): the top services, worst first, when the cloud sends them.
    if (e.services?.state === 'ok' && e.services.items.length) {
      const col = { failing: 'var(--red)', slow: 'var(--amber)', ok: 'var(--green)' };
      const spark = (pts, c) => { const w = 110; const h = 34; const d = pts.map((p, i) => `${i ? 'L' : 'M'}${(i * w / (pts.length - 1)).toFixed(1)} ${(h - p * (h - 4)).toFixed(1)}`).join(' '); return `<svg width="${w}" height="${h}" viewBox="0 0 ${w} ${h}" aria-hidden="true"><path d="${d}" fill="none" stroke="${c}" stroke-width="2"/></svg>`; };
      const signal = (s) => s.status === 'slow' && s.p95Ms != null ? [`p95 ${s.p95Ms >= 1000 ? `${(s.p95Ms / 1000).toFixed(1)} s` : `${s.p95Ms} ms`}`, 'var(--amber)'] : [`${(s.errorRate * 100).toFixed(1)}% err`, s.status === 'failing' ? 'var(--red)' : 'var(--muted)'];
      const rpm = (n) => n >= 1000 ? `${(n / 1000).toFixed(1)}k` : `${Math.round(n)}`;
      return hdr('ENVIRONMENT') + `<div style="position:absolute;top:84px;left:63px;width:340px;display:flex;flex-direction:column;gap:14px">${e.services.items.map((s) => { const [sig, sc] = signal(s); return `<div style="display:flex;align-items:center;gap:10px"><span style="width:10px;height:10px;border-radius:50%;background:${col[s.status]};flex:none"></span><div style="flex:1;min-width:0"><div style="font-size:19px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis">${esc(s.name)}</div><div style="font-size:14px;color:var(--muted)">${rpm(s.requestsPerMin)}/min · <span style="color:${sc}">${sig}</span></div></div>${spark(s.sparkline, s.status === 'ok' ? 'var(--blue)' : col[s.status])}</div>`; }).join('')}</div>`
        + `<div class="foot" style="bottom:100px;color:var(--muted)">${e.services.healthy ? `+${e.services.healthy} healthy · ` : ''}last hour</div>` + dots(BLUEBOX.length, 4);
    }
    const kv = (k, v, c = 'var(--text)') => `<div style="display:flex;justify-content:space-between;font-size:15px;height:26px;align-items:center"><span class="muted">${k}</span><span style="color:${c}">${v}</span></div>`;
    const att = e.attention.state === 'ok' ? e.attention : null;
    const need = att ? (att.entities?.n ?? att.services.n) : 0;
    const d = bbDots(t, 'environment');
    if (e.traffic.state !== 'ok' && !att) return bbHdr('ENVIRONMENT') + unavailable(e.traffic.reason, e.traffic.asOf ?? t.sources.dynatrace?.lastOkAt, 'Dynatrace') + d;
    let html = bbHdr('ENVIRONMENT', need ? pill(`${need} need attention`, 'amber') : '');
    html += e.traffic.state === 'ok'
      ? `<div style="position:absolute;top:80px;left:0;right:0;text-align:center"><span style="font-size:50px;font-weight:700;letter-spacing:-.02em">${(e.traffic.requestsPerMin / 1000).toFixed(1)}k</span><span style="font-size:16px;color:var(--muted)"> req/min · last hour</span></div>`
      : `<div style="position:absolute;top:84px;left:0;right:0;text-align:center" class="unavail"><span style="font-size:30px;font-weight:600">—</span><div style="font-size:14px">req/min needs Dynatrace</div></div>`;
    html += `<div style="position:absolute;top:150px;left:98px;width:270px">`;
    if (att) {
      if (att.entities) html += kv('Entities', `${att.entities.n} of ${att.entities.of} need attention`, 'var(--amber)');
      html += kv('Services', `${att.services.n} of ${att.services.of}${att.basis === 'bluebox_services' ? ' with problems' : ''}`, att.services.n ? 'var(--amber)' : 'var(--text)');
      if (att.kubernetes != null) html += kv('Kubernetes', att.kubernetes);
    } else html += `<div class="unavail" style="font-size:14px">attention: ${esc(e.attention.reason)}</div>`;
    html += `</div>`;
    html += e.telemetry.state === 'ok'
      ? `<div style="position:absolute;top:244px;left:83px;width:300px"><div style="display:flex;justify-content:space-between;align-items:baseline"><span class="label">TELEMETRY</span><span><b style="font-size:22px">${e.telemetry.eventsPerMin.toLocaleString('en')}</b> <span style="font-size:13px;color:var(--muted)">events/min</span></span></div>${sparkline(e.telemetry.sparkline, 'var(--blue)')}${e.telemetry.sources ? `<div style="display:flex;justify-content:space-between;font-size:13px;color:var(--muted);margin-top:2px"><span>last event: ${e.telemetry.lastEventAt ? age(e.telemetry.lastEventAt) : '—'}</span><span>sources ${e.telemetry.sources.n} / ${e.telemetry.sources.of}</span></div>` : ''}</div>`
      : `<div style="position:absolute;top:262px;left:83px;width:300px;text-align:center" class="unavail"><span class="label" style="color:var(--grey)">TELEMETRY</span><div style="font-size:14px;margin-top:6px">${e.telemetry.reason === 'dynatrace_not_connected' ? 'connect your own Dynatrace' : esc(e.telemetry.reason)}</div></div>`;
    return html + d;
  },

  prs(t) {
    const prs = t.github.prs;
    // Screen set v2: what GitHub shows, no status icon. Checks ✓ green / spinner amber / ✗ red, comments, repo #n.
    const BUBBLE = '<svg width="16" height="15" viewBox="0 0 16 15" aria-hidden="true"><path d="M3 1.5h10a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2H7l-3.5 3v-3H3a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2Z" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linejoin="round"/></svg>';
    const checksState = (p) => p.checksState ?? (p.status === 'running' ? 'running' : p.status === 'changes_requested' && p.checks && p.checks.n < p.checks.of ? 'failing' : 'passing');
    const checks = (p) => {
      if (!p.checks) return '';
      const st = checksState(p);
      const c = st === 'failing' ? 'var(--red)' : st === 'running' ? 'var(--amber)' : 'var(--green)';
      return `<span style="color:${c}">${st === 'running' ? '<span class="spin" style="width:11px;height:11px"></span>' : st === 'failing' ? '✗' : '✓'} ${p.checks.n}/${p.checks.of}</span> `;
    };
    const meta = (p) => `${checks(p)}${p.comments ? `<span style="color:var(--muted)">${BUBBLE} ${p.comments}</span> ` : ''}${esc(p.repo.split('/')[1])} #${p.number}`;
    const right = (p) => p.status === 'ready' ? pill('ready', 'green') : p.status === 'review' ? pill('review', 'amber') : '';
    const sub = (p) => `${p.repo.split('/')[1]} #${p.number} · ${p.status === 'running' && p.checks ? `CI ${p.checks.n}/${p.checks.of}` : p.status === 'ready' && p.approvals ? `${p.approvals.n}/${p.approvals.of} · ${p.checks.n}/${p.checks.of}` : p.status.replace('_', ' ')}`;
    if (!prs.length) return repoHdr('PULL REQUESTS') + (t.sources.github.status === 'ok' ? emptyState('No open pull requests', 'Counts open pull requests in your repositories', t.sources.github.lastOkAt) : unavailable('source_error', t.sources.github.lastOkAt, 'GitHub')) + dots(GITHUB.length, 0);
    return repoHdr('PULL REQUESTS', `<span class="cnt">${prs.length}</span>`)
      + `<div class="list">${prs.map((p, k) => row(null, p.title, sub(p), right(p), { isNew: p.isNew, sel: k === state.sel, i: k, ticker: k === 0, subHtml: meta(p) })).join('')}</div>`
      + foot(t.autoMergePaused ? '<span style="color:var(--amber)">auto-merge paused · stand the cube up</span>' : 'green → hold to merge') + dots(GITHUB.length, 0);
  },

  agents(t) {
    // Coding agents (ADR 0007): dark orange context, nothing actionable from the cube.
    const a = t.agents;
    const label = { needs_approval: 'approve', needs_answer: 'answer', needs_review: 'review', working: 'working', done: 'done', failed: 'failed', idle: 'idle' };
    const icon = (st) => st === 'needs_approval' ? WARN() : st === 'needs_answer' ? `<svg width="22" height="22" viewBox="0 0 22 22" aria-hidden="true"><circle cx="11" cy="11" r="9" fill="none" stroke="var(--amber)" stroke-width="2.2"/><path d="M8.5 8.5a2.5 2.5 0 1 1 3.4 2.3c-.6.3-.9.8-.9 1.4v.6" fill="none" stroke="var(--amber)" stroke-width="2.2" stroke-linecap="round"/><circle cx="11" cy="16" r="1.3" fill="var(--amber)"/></svg>`
      : st === 'needs_review' ? `<svg width="24" height="18" viewBox="0 0 24 18" aria-hidden="true"><path d="M2 9s4-7 10-7 10 7 10 7-4 7-10 7S2 9 2 9Z" fill="none" stroke="var(--amber)" stroke-width="2.2"/><circle cx="12" cy="9" r="3" fill="var(--amber)"/></svg>`
      : st === 'working' ? SPIN : st === 'done' ? CHECK() : st === 'failed' ? CROSS : RING;
    // Source mark: a generic letter badge, no third-party logos.
    const mark = (src) => `<span style="display:inline-block;width:20px;height:20px;border-radius:5px;border:1.5px solid #C2B5AA;color:#C2B5AA;font-size:12px;font-weight:700;line-height:17px;text-align:center;margin-right:6px">${src === 'copilot' ? 'G' : 'C'}</span>`;
    const hero = { need_you: [`${a.waiting} need you`, '#F5C451'], failed: [`${a.failed} failed`, 'var(--red)'], working: [`${a.working} working`, '#EEF0F5'], sessions: [`${a.total} sessions`, '#EEF0F5'] }[a.hero];
    const line = (x) => [label[x.state], x.state === 'idle' ? null : age(x.since), x.detail].filter(Boolean).join(' · ');
    const shown = a.sessions.slice(0, 2);
    return `<svg class="ring" viewBox="0 0 466 466" aria-hidden="true"><circle cx="233" cy="233" r="230" fill="none" stroke="#E8692A" stroke-width="6" ${a.hero === 'need_you' ? 'style="animation:breathe 2.4s ease-in-out infinite"' : ''}/></svg>`
      + `<div class="hdr" style="color:#E8692A">CODING AGENTS</div>`
      + `<div style="position:absolute;top:84px;left:0;right:0;text-align:center;font-size:44px;font-weight:700;color:${hero[1]}${a.hero === 'need_you' ? ';animation:agentsBreathe 2.4s ease-in-out infinite' : ''}">${esc(hero[0])}</div>`
      + `<div class="list" style="top:160px">${shown.map((x) => `<div class="row"><span class="ic">${icon(x.state)}</span><span class="ttl">${mark(x.source)}${esc(x.title || x.project)}<span class="sub" style="color:#C2B5AA">${esc(line(x))}</span></span></div>`).join('')}</div>`
      + (a.total > shown.length ? `<div class="foot" style="bottom:96px;color:#C2B5AA">+${a.total - shown.length} more</div>` : '')
      + foot('<span style="color:#C2B5AA">answer on your laptop</span>');
  },

  issues(t) {
    // ISSUES (screen set v2, header renamed by ADR 0024): reviews first (the cloud sorts), then issues with their type badge (ADR 0020).
    const is = t.github.issues;
    const reviews = is.filter((i) => i.kind === 'review_requested').length;
    const EYE = '<svg width="24" height="18" viewBox="0 0 24 18" aria-hidden="true"><path d="M2 9s4-7 10-7 10 7 10 7-4 7-10 7S2 9 2 9Z" fill="none" stroke="var(--amber)" stroke-width="2.2"/><circle cx="12" cy="9" r="3" fill="var(--amber)"/></svg>';
    const typeBadge = (ty) => { const c = ty.toUpperCase().slice(0, 10); const [fg, bg] = c === 'BUG' ? ['var(--red)', '#3A1820'] : c === 'FEATURE' ? ['#A9C2FF', '#172E6E'] : ['#C9CDD6', '#2E3038']; return `<span style="background:${bg};color:${fg};border-radius:5px;padding:0 6px;font-size:12px;font-weight:600;letter-spacing:.06em">${esc(c)}</span> `; };
    const meta = (i) => { const where = `${esc(i.repo.split('/')[1])} #${i.number}`; return i.kind === 'review_requested' ? `<span style="color:var(--amber)">review · ${where}</span>` : i.type ? `${typeBadge(i.type)}${where}` : `issue · ${where}`; };
    if (!is.length) return repoHdr('ISSUES') + (t.sources.github.status === 'ok' ? emptyState('Nothing for you', 'Counts issues and review requests assigned to you', t.sources.github.lastOkAt) : unavailable('source_error', t.sources.github.lastOkAt, 'GitHub')) + dots(GITHUB.length, 1);
    return repoHdr('ISSUES', `<span class="cnt">${is.length}</span>${reviews ? pill(`${reviews} review${reviews === 1 ? '' : 's'}`, 'amber') : ''}`)
      + `<div class="list">${is.map((i, k) => row(i.kind === 'review_requested' ? EYE : '', i.title, '', '', { isNew: i.isNew, sel: k === state.sel, i: k, ticker: k === 0, subHtml: meta(i) })).join('')}</div>`
      + foot('reply on GitHub') + dots(GITHUB.length, 1);
  },
};

// ---------- detail screens --------------------------------------------------------------------

function mergeScreen(p, progress) {
  return `<svg class="ring" viewBox="0 0 466 466" aria-hidden="true"><circle cx="233" cy="233" r="219" fill="none" stroke="#1E2236" stroke-width="14"/>${arc(219, progress, 'var(--green)')}</svg>
    <div class="hdr" style="top:58px;color:var(--green)"><span style="width:11px;height:11px;border-radius:50%;background:var(--green)"></span>${progress >= 1 ? 'MERGED' : 'READY TO MERGE'}</div>
    <div style="position:absolute;top:96px;left:63px;width:340px;text-align:center"><div class="mono" style="font-size:16px;color:var(--muted)">${esc(p.repo.split('/')[1])} · #${p.number}</div><div style="font-size:26px;font-weight:700;line-height:1.15;margin-top:2px">${esc(p.title)}</div>
    <div class="mono" style="font-size:15px;color:var(--muted);margin-top:4px"><span style="color:var(--green)">+${p.additions ?? 0}</span> <span style="color:var(--red)">−${p.deletions ?? 0}</span> · ${p.files ?? 0} file${p.files === 1 ? '' : 's'} · risk: ${p.risk ?? '—'}</div></div>
    <div style="position:absolute;top:212px;left:113px;width:240px;display:flex;flex-direction:column;gap:6px;font-size:17px">
      <div style="display:flex;align-items:center;gap:10px">${CHECK()}<span>${p.approvals ? `${p.approvals.n}/${p.approvals.of}` : '—'} approvals</span></div>
      <div style="display:flex;align-items:center;gap:10px">${CHECK()}<span>${p.checks ? `${p.checks.n}/${p.checks.of}` : '—'} checks</span></div>
      <div style="display:flex;align-items:center;gap:10px">${CHECK()}<span>no conflicts</span><span class="mono" style="margin-left:auto;font-size:13px;color:var(--muted)">${esc(p.sha.slice(0, 7))}</span></div></div>
    <div style="position:absolute;bottom:62px;left:0;right:0;text-align:center"><div style="font-size:17px;font-weight:600">${progress >= 1 ? 'squash & merge sent' : 'hold 1.5 s → squash & merge'}</div><div style="font-size:14px;color:var(--muted);margin-top:2px">“summarize” → voice summary</div></div>`;
}

function reportScreen(inv) {
  // In the firmware this comes from the `report` reply to a `get_report` message; the simulator shows a placeholder.
  return `<div class="hdr" style="top:50px">${inv.status === 'resolved' ? pill('Resolved', 'green') : pill('Investigating', 'blue')}<span class="mono" style="letter-spacing:0;font-weight:500;color:var(--muted)">${esc(inv.entity ?? '')}</span></div>
    <div style="position:absolute;top:84px;left:73px;width:320px;text-align:center"><div style="font-size:23px;font-weight:700;line-height:1.15">${esc(inv.title)}</div><div style="font-size:14px;color:var(--muted);margin-top:4px">${esc(inv.id)} · ${age(inv.updatedAt)} ago</div></div>
    <div style="position:absolute;top:156px;left:78px;width:310px;display:flex;flex-direction:column;gap:8px;font-size:15px;line-height:20px">
      <div><span class="label">ROOT CAUSE</span><br><span class="unavail">get_report("${esc(inv.id)}") → cloud</span></div>
      <div><span class="label">TRACKING ISSUE</span><br><span class="unavail">from report.trackingIssue</span></div></div>
    <div class="btns" style="top:326px"><button class="btn light" type="button">▶ Read aloud</button><button class="btn primary" type="button">● Reply</button></div>
    <div class="foot" style="bottom:46px">swipe from edge → back</div>`;
}

function incidentScreen(t) {
  const i = t.incident;
  return `<svg class="ring" viewBox="0 0 466 466" aria-hidden="true"><circle cx="233" cy="233" r="222" fill="none" stroke="var(--red)" stroke-width="10" style="animation:breathe 1s ease-in-out infinite"/></svg>
    <div class="hdr" style="top:62px;color:var(--red)">PROBLEM · NOBODY ON IT</div>
    <div style="position:absolute;top:104px;left:63px;width:340px;text-align:center"><div class="mono" style="font-size:16px;color:var(--muted)">${esc(i.entity)}</div><div style="font-size:30px;font-weight:700;line-height:1.15;margin-top:4px">${esc(i.title)}</div><div style="font-size:17px;color:#C9CDD6;margin-top:10px;line-height:1.35">${esc(i.detail ?? '')}</div></div>
    <div class="btns" style="top:300px"><button class="btn light" type="button">Report</button><button class="btn" style="background:#7F1D1D;color:var(--text)" type="button">Ask</button></div>
    <div class="foot" style="bottom:52px">since ${age(i.since)} ago · LED windows: red</div>`;
}

const pausedScreen = () => `<div class="center"><svg width="56" height="56" viewBox="0 0 56 56" aria-hidden="true"><circle cx="28" cy="28" r="26" fill="none" stroke="var(--amber)" stroke-width="3"/><rect x="19" y="17" width="6" height="22" rx="2" fill="var(--amber)"/><rect x="31" y="17" width="6" height="22" rx="2" fill="var(--amber)"/></svg>
  <div style="font-size:26px;font-weight:700;color:var(--amber)">Auto-merge paused</div><div style="font-size:16px;color:#C9CDD6;width:300px;line-height:1.35">Bluebox still opens PRs, but each one waits for you.<br>Stand the cube up to resume.</div></div>`;

const offlineScreen = (t) => `<div class="center"><svg width="60" height="48" viewBox="0 0 60 48" aria-hidden="true"><path d="M6 18a34 34 0 0 1 48 0M14 27a22 22 0 0 1 32 0M22 36a10 10 0 0 1 16 0" fill="none" stroke="var(--grey)" stroke-width="4" stroke-linecap="round"/><path d="M8 44 52 4" stroke="var(--red)" stroke-width="4" stroke-linecap="round"/></svg>
  <div style="font-size:24px;font-weight:700">No connection</div><div style="font-size:16px;color:var(--muted);width:300px;line-height:1.35">Last known state from ${new Date(t.updatedAt).toLocaleTimeString('en', { hour: '2-digit', minute: '2-digit' })} — may be stale.<br>Retrying in 20 s.</div></div>`;

const ambientScreen = () => `<div class="center"><div style="font-size:64px;font-weight:300;letter-spacing:-.02em;color:#7A8BA8">${new Date().toLocaleTimeString('en', { hour: '2-digit', minute: '2-digit' })}</div><div style="display:flex;gap:14px;margin-top:8px"><span style="width:10px;height:10px;border-radius:50%;background:#2F5FA8"></span><span style="width:10px;height:10px;border-radius:50%;background:#7A6230"></span><span style="width:10px;height:10px;border-radius:50%;background:#2A3A58"></span></div></div>`;

// ---------- render ---------------------------------------------------------------------------

const hasAgents = (t) => t.agents?.state === 'ok' && t.agents.total > 0;
const blueboxScreens = (t) => BLUEBOX.filter((k) => k !== 'environment' || dtConnected(t));
const contextScreens = (c, t = state.twin) => c === 'github' ? GITHUB : c === 'agents' ? AGENTS : blueboxScreens(t);
const bbDots = (t, k) => { const l = blueboxScreens(t); return l.length > 1 ? dots(l.length, l.indexOf(k)) : ''; };
const nextContext = (t, c) => c === 'bluebox' ? 'github' : c === 'github' && hasAgents(t) ? 'agents' : 'bluebox';

function currentList() {
  const t = state.twin;
  if (state.context === 'agents') return [];
  if (state.context === 'github') return GITHUB[state.index] === 'prs' ? t.github.prs : t.github.issues;
  return contextScreens('bluebox')[state.index] === 'investigations' && t.investigations.state === 'ok' ? t.investigations.items : [];
}

function render() {
  const t = state.twin;
  if (!t) return;
  let html;
  if (!state.awake) html = ambientScreen();
  else if (state.offline) html = offlineScreen(t);
  else if (state.onSide) html = pausedScreen();
  else if (t.mode === 'incident' && !state.detail) html = incidentScreen(t);
  else if (state.detail?.kind === 'merge') html = mergeScreen(state.detail.pr, state.detail.progress);
  else if (state.detail?.kind === 'report') html = reportScreen(state.detail.inv);
  else {
    if (state.context === 'agents' && !hasAgents(t)) { state.context = 'bluebox'; state.index = 0; }
    const list = contextScreens(state.context, t);
    if (state.index >= list.length) state.index = 0;
    html = screens[list[state.index]](t);
  }
  screen.innerHTML = `<div class="scr${state.context === 'agents' && !state.detail ? ' agents' : ''}">${html}</div>`;
  startTickers();

  for (const win of document.querySelectorAll('.win')) {
    const led = state.offline ? { color: 'off', pattern: 'solid' } : t.leds[win.dataset.face];
    win.dataset.color = led.color; win.dataset.pattern = led.pattern;
  }
  renderFields(t);
}

// Top fields (ADR 0010), as the firmware lights them: the twin's `leds.fields`, a dim neutral glow when
// offline or when the twin has none, REPO amber while the cube lies on its side.
const FIELD_COLORS = { blue: '#0052FF', white: '#dfe6ff', green: '#2fbf74', amber: '#e0a040', red: '#d9453d', grey: '#2c3146', off: '#0b0d1f' };
function renderFields(t) {
  const neutral = { color: 'grey', pattern: 'solid' };
  const fields = state.offline || !t.leds.fields ? { observe: neutral, repo: neutral, coding: neutral } : { ...t.leds.fields };
  if (state.onSide && !state.offline && t.mode !== 'incident' && t.leds.fields) fields.repo = { color: 'amber', pattern: 'solid' };
  for (const el of document.querySelectorAll('.field')) {
    const f = fields[el.dataset.field];
    el.dataset.color = f.color; el.dataset.pattern = f.pattern;
    if (f.alt) el.dataset.alt = f.alt; else delete el.dataset.alt;
    el.style.setProperty('--c1', FIELD_COLORS[f.color]);
    el.style.setProperty('--c2', FIELD_COLORS[f.alt ?? f.color]);
    el.title = f.alt ? `${f.color} ⇄ ${f.alt}` : `${f.color} ${f.pattern}`;
  }
}

// ---------- events to the cloud --------------------------------------------------------------

function emit(event) {
  const line = JSON.stringify({ at: new Date().toISOString(), ...event });
  eventsEl.textContent = `${line}\n${eventsEl.textContent}`.split('\n').slice(0, 12).join('\n');
}

// ---------- input ----------------------------------------------------------------------------

function wake() { if (!state.awake) { state.awake = true; emit({ type: 'lift' }); } }

function back() {
  if (state.detail) { state.detail = null; } else { state.index = 0; }
  render();
}

function tap() {
  wake();
  const list = currentList();
  const item = list[state.sel];
  if (!item || state.detail) return;
  if (state.context === 'github' && GITHUB[state.index] === 'prs') {
    if (item.status === 'ready') { state.detail = { kind: 'merge', pr: item, progress: 0 }; }
  } else if (contextScreens('bluebox')[state.index] === 'investigations') {
    state.detail = { kind: 'report', inv: item };
    emit({ type: 'get_report', requestId: crypto.randomUUID(), investigationId: item.id });
  }
  render();
}

function holdStart() {
  if (state.detail?.kind !== 'merge' || state.twin.autoMergePaused || state.onSide) return;
  const pr = state.detail.pr;
  emit({ type: 'issue_hold_token', requestId: crypto.randomUUID(), repo: pr.repo, number: pr.number, sha: pr.sha });
  const start = performance.now();
  state.hold = requestAnimationFrame(function step(now) {
    const progress = Math.min(1, (now - start) / HOLD_MS);
    state.detail.progress = progress;
    render();
    if (progress < 1) state.hold = requestAnimationFrame(step);
    else { emit({ type: 'hold_merge', requestId: crypto.randomUUID(), repo: pr.repo, number: pr.number, sha: pr.sha, token: 'sim-token' }); state.hold = null; }
  });
}

function holdEnd() {
  if (state.hold) { cancelAnimationFrame(state.hold); state.hold = null; if (state.detail) { state.detail.progress = 0; render(); } }
}

screen.addEventListener('keydown', (e) => {
  const keys = { ArrowRight: 1, ArrowLeft: -1 };
  if (e.key in keys) { wake(); if (!state.detail) { const n = contextScreens(state.context).length; state.index = (state.index + keys[e.key] + n) % n; state.sel = 0; } render(); }
  else if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
    wake();
    if (state.detail) { const list = currentList(); state.sel = Math.max(0, Math.min(list.length - 1, state.sel + (e.key === 'ArrowDown' ? 1 : -1))); }
    else { state.context = nextContext(state.twin, state.context); state.index = 0; state.sel = 0; }
    render();
  }
  else if (e.key === 'Tab' && !e.shiftKey && currentList().length) { e.preventDefault(); state.sel = (state.sel + 1) % currentList().length; render(); }
  else if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); tap(); }
  else if (e.key === 'Escape') back();
});
screen.addEventListener('click', (e) => {
  const r = e.target.closest('.row'); if (r && r.dataset.i !== '') { state.sel = Number(r.dataset.i); tap(); } else wake(), render();
});
screen.addEventListener('mousedown', holdStart);
window.addEventListener('mouseup', holdEnd);

$('lift').addEventListener('click', () => { wake(); render(); });
$('putdown').addEventListener('click', () => { state.awake = false; state.detail = null; emit({ type: 'put_down' }); render(); });
$('side').addEventListener('click', (e) => { state.onSide = !state.onSide; e.currentTarget.setAttribute('aria-pressed', String(state.onSide)); emit({ type: 'orientation', orientation: state.onSide ? 'side' : 'upright' }); render(); });
$('offline').addEventListener('click', (e) => { state.offline = !state.offline; e.currentTarget.setAttribute('aria-pressed', String(state.offline)); render(); });

// ---------- twin loading ---------------------------------------------------------------------

async function loadExample(name) {
  const res = await fetch(`${EXAMPLES_PATH}${name}.json`);
  if (!res.ok) throw new Error(`${res.status} loading ${name}`);
  applyTwin(await res.json());
}

function applyTwin(twin) {
  state.twin = twin; state.detail = null; state.sel = 0;
  $('json').value = JSON.stringify(twin, null, 2);
  render();
}

const select = $('twin');
for (const name of EXAMPLES) { const o = document.createElement('option'); o.value = name; o.textContent = name; select.append(o); }
select.addEventListener('change', () => loadExample(select.value).catch((err) => { eventsEl.textContent = String(err); }));
$('json').addEventListener('blur', () => { try { applyTwin(JSON.parse($('json').value)); } catch (err) { eventsEl.textContent = `twin JSON: ${err.message}`; } });

loadExample(EXAMPLES[0]).then(() => { state.awake = true; render(); screen.focus(); }).catch((err) => {
  screen.innerHTML = `<div class="scr"><div class="center" style="padding:40px"><div style="font-size:18px;font-weight:600">Can’t load examples</div><div class="muted" style="font-size:14px">${esc(err.message)}<br>Serve the repo root and open /src/Cube.Simulator/</div></div></div>`;
});
