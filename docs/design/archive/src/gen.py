import json, os, sys
OUT = sys.argv[1]
BG='#000020'; TX='#EEF0F5'; MU='#8B90A0'; LINE='#1E2236'
BLUE='#2E7BFF'; AMB='#F5C451'; RED='#FF7A7A'; GRN='#5EE39A'; GREY='#5B6178'; LINK='#8FB0FF'

CSS = """
body{margin:0}
a{color:#8B90A0}a:hover{color:#EEF0F5}
.scr{width:466px;height:466px;box-sizing:border-box;border-radius:50%;background:#000020;position:relative;overflow:hidden;font-family:'Inter',system-ui,sans-serif;color:#EEF0F5}
.mono{font-family:'JetBrains Mono',ui-monospace,monospace}
.hdr{position:absolute;top:46px;left:0;right:0;display:flex;justify-content:center;align-items:center;gap:8px;font-size:15px;letter-spacing:.12em;font-weight:600;color:#E6E8EE}
.cnt{display:inline-block;padding:0 8px;border-radius:6px;background:#14172A;border:1px solid #3A3F55;color:#EEF0F5;letter-spacing:0;font-size:13px;font-weight:500;line-height:20px}
.list{position:absolute;left:63px;width:340px;top:96px}
.row{display:flex;align-items:center;gap:12px;height:52px;border-bottom:1px solid #1E2236}
.row:last-child{border-bottom:none}
.ttl{flex:1;min-width:0;font-size:18px;line-height:22px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.sub{font-size:13px;color:#8B90A0;line-height:16px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.age{font-size:14px;color:#8B90A0;font-family:'JetBrains Mono',ui-monospace,monospace}
.chip{display:inline-block;padding:0 8px;border-radius:6px;font-size:13px;font-weight:500;line-height:20px;white-space:nowrap;letter-spacing:0}
.new{box-shadow:inset 3px 0 0 #2E7BFF;background:linear-gradient(90deg,#0E1A3A,rgba(14,26,58,0));padding-left:8px;margin-left:-8px}
.foot{position:absolute;bottom:58px;left:0;right:0;text-align:center;font-size:14px;color:#8B90A0}
.dots{position:absolute;bottom:30px;left:0;right:0;display:flex;justify-content:center;gap:7px}
.dot{width:7px;height:7px;border-radius:50%;background:#2A2F45}
.dot.on{background:#EEF0F5;width:18px;border-radius:4px}
.ic{width:24px;height:24px;flex:none;display:flex;align-items:center;justify-content:center}
.spin{width:18px;height:18px;border-radius:50%;border:3px solid #2A2F45;border-top-color:#EEF0F5;box-sizing:border-box;animation:spin 1.1s linear infinite}
.pulse{animation:pulse 2.4s ease-in-out infinite}
@keyframes spin{to{transform:rotate(360deg)}}
@keyframes pulse{0%,100%{opacity:1}50%{opacity:.45}}
@media (prefers-reduced-motion: reduce){.spin,.pulse{animation:none}}
"""

def doc(title, body, props=None, js=None):
    props = props or {}
    props["$preview"] = {"width":466,"height":466} if "$preview" not in props else props["$preview"]
    js = js or "return {};"
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>{title}</title>
<script src="./support.js"></script>
</head>
<body>
<x-dc>
<helmet>
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Inter:wght@400;500;600;700&amp;family=JetBrains+Mono:wght@500;700&amp;display=swap">
<style>{CSS}</style>
</helmet>
{body}
</x-dc>
<script type="text/x-dc" data-dc-script data-props='{json.dumps(props, ensure_ascii=False)}'>
class Component extends DCLogic {{
  renderVals() {{
    {js}
  }}
}}
</script>
</body>
</html>
"""

def dots(n, on):
    return '<div class="dots">' + ''.join(f'<span class="dot{" on" if i==on else ""}"></span>' for i in range(n)) + '</div>'

def check(c=GRN): return f'<svg width="22" height="22" viewBox="0 0 22 22" aria-hidden="true"><path d="M4 11.5 9 16 18 6" fill="none" stroke="{c}" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round"/></svg>'
def cross(c=RED): return f'<svg width="20" height="20" viewBox="0 0 20 20" aria-hidden="true"><path d="M5 5 15 15M15 5 5 15" fill="none" stroke="{c}" stroke-width="2.8" stroke-linecap="round"/></svg>'
def doc_ic(c=BLUE): return f'<svg width="20" height="22" viewBox="0 0 20 22" aria-hidden="true"><rect x="3" y="2" width="14" height="18" rx="3" fill="none" stroke="{c}" stroke-width="2.2"/><path d="M7 8h6M7 12h6M7 16h4" stroke="{c}" stroke-width="2" stroke-linecap="round"/></svg>'
def ring(c=GREY): return f'<svg width="18" height="18" viewBox="0 0 18 18" aria-hidden="true"><circle cx="9" cy="9" r="6.5" fill="none" stroke="{c}" stroke-width="2.4" stroke-dasharray="3 3"/></svg>'
def clock(c=GREY): return f'<svg width="20" height="20" viewBox="0 0 20 20" aria-hidden="true"><circle cx="10" cy="10" r="7.5" fill="none" stroke="{c}" stroke-width="2"/><path d="M10 6v4l3 2" fill="none" stroke="{c}" stroke-width="2" stroke-linecap="round"/></svg>'
def warn(c=AMB): return f'<svg width="22" height="20" viewBox="0 0 22 20" aria-hidden="true"><path d="M11 2 20.5 18h-19Z" fill="none" stroke="{c}" stroke-width="2.2" stroke-linejoin="round"/><path d="M11 8v4.5" stroke="{c}" stroke-width="2.2" stroke-linecap="round"/><circle cx="11" cy="15.3" r="1.3" fill="{c}"/></svg>'
SPIN = '<span class="spin"></span>'
import sys as _s; _s.path.insert(0, os.path.dirname(__file__)); import logo as _logo
def mono_b(size=26):
    return _logo.svg(size)
def chip(text, fg, bg): return f'<span class="chip" style="color:{fg};background:{bg};border:1px solid {fg}55">{text}</span>'
P_RES = chip('Resolved', '#6EE7A0', '#0E2A1C')
P_INV = chip('Investigating', '#A9C2FF', '#172E6E')
P_HIGH = chip('HIGH', '#F5C451', '#3A2E0A')
P_WARN = chip('WARN', '#F5C451', '#3A2E0A')
P_NEW = lambda t: chip(t, '#A9C2FF', '#172E6E')
CH_READY = P_RES
CH_ERR = chip('Error', RED, '#3A1820')
CH_SLOW = chip('Slowdown', AMB, '#3A2E0A')

def row(icon, title, sub=None, right='', new=False):
    s = f'<div class="sub">{sub}</div>' if sub else ''
    return f'<div class="row{" new" if new else ""}"><span class="ic">{icon}</span><div style="flex:1;min-width:0"><div class="ttl">{title}</div>{s}</div>{right}</div>'

def scr(inner, label):
    return f'<div class="scr" role="img" aria-label="{label}">\n{inner}\n</div>'

files = {}
NB = 6  # bluebox carousel length
NG = 2

# ---------- U1 Pickup ----------
u1 = f'''
  <svg viewBox="0 0 466 466" width="466" height="466" style="position:absolute;inset:0" aria-hidden="true">
    <circle cx="233" cy="233" r="214" fill="none" stroke="#1E2236" stroke-width="14"/>
    <circle class="pulse" cx="233" cy="233" r="214" fill="none" stroke="{{{{accent}}}}" stroke-width="14" stroke-linecap="round" stroke-dasharray="{{{{arc}}}} 1345" transform="rotate(-90 233 233)"/>
    <circle cx="233" cy="233" r="194" fill="none" stroke="{RED}" stroke-width="5" stroke-linecap="round" stroke-dasharray="{{{{esc}}}} 1219" transform="rotate(-90 233 233)"/>
  </svg>
  <div class="hdr" style="top:58px">{mono_b(24)}<span style="letter-spacing:0;font-weight:500">fabulous-app</span></div>
  <div style="position:absolute;top:118px;left:0;right:0;text-align:center">
    <div style="font-size:84px;font-weight:700;line-height:1;letter-spacing:-.03em">{{{{pct}}}}<span style="font-size:40px;color:{MU}">%</span></div>
    <div style="font-size:17px;color:{MU};margin-top:6px">PRs with no human · 30 days</div>
    <div class="mono" style="font-size:16px;margin-top:6px">29 / 38 · <span style="color:{RED}">1 reverted</span></div>
  </div>
  <div style="position:absolute;top:290px;left:83px;width:300px;padding:10px 14px;box-sizing:border-box;border-radius:14px;background:#12152A">
    <div style="font-size:13px;letter-spacing:.12em;color:{MU};font-weight:600">WHILE YOU WERE AWAY · 2 h</div>
    <div style="display:flex;justify-content:space-between;margin-top:6px;font-size:16px">
      <span><b>2</b> findings</span><span style="color:{BLUE}"><b>3</b> reports</span><span style="color:{AMB}"><b>1</b> PR</span>
    </div>
  </div>
  {dots(NB,0)}'''
files['U1-Pickup.dc.html'] = doc('Pickup', scr(u1,'Pickup: 76 percent autonomy, while you were away'),
  {"autonomy":{"editor":"range","default":0.76,"min":0,"max":1,"step":0.01},"escape":{"editor":"range","default":0.03,"min":0,"max":0.3,"step":0.01},"accent":{"editor":"color","default":BLUE,"options":[BLUE,"#3B82F6","#22D3EE"]}},
  "const a=this.props.autonomy??0.76, e=this.props.escape??0.03; return {pct:Math.round(a*100), arc:Math.round(1345*a), esc:Math.round(1219*e), accent:this.props.accent??'#5B9DFF'};")

# ---------- U2 Investigations ----------
u2rows = ''.join([
  row(SPIN, 'Error rate increase', 'checkout-service · 8 h', P_INV, new=True),
  row(check(), 'Failure rate increase', 'cart-service · 7 h', P_RES, new=True),
  row(check(), 'Latency spike', 'payments-api · 10 h', P_RES, new=True),
  row(check(), 'Slow dependency call', 'inventory-service · 1 d', P_RES, new=True),
])
u2 = f'''
  <div class="hdr">INVESTIGATIONS <span class="cnt">4 total</span>{P_NEW('4 new')}</div>
  <div class="list" style="top:104px">{u2rows}</div>
  <div class="foot">tap → report · hold → ask</div>
  {dots(NB,1)}'''
files['U2-Investigations.dc.html'] = doc('Investigations', scr(u2,'Today’s investigations with status'))

# ---------- U2a Report ----------
btn = lambda ic,t,bg,fg: f'<div style="flex:1;height:58px;border-radius:29px;background:{bg};color:{fg};display:flex;align-items:center;justify-content:center;gap:10px;font-size:18px;font-weight:600">{ic}{t}</div>'
play = f'<svg width="18" height="18" viewBox="0 0 18 18" aria-hidden="true"><path d="M5 3 15 9 5 15Z" fill="{BG}"/></svg>'
mic = f'<svg width="18" height="22" viewBox="0 0 18 22" aria-hidden="true"><rect x="5" y="2" width="8" height="12" rx="4" fill="{TX}"/><path d="M2 10a7 7 0 0 0 14 0M9 17v3" fill="none" stroke="{TX}" stroke-width="2" stroke-linecap="round"/></svg>'
u2a = f'''
  <div class="hdr" style="top:50px">{P_RES}<span class="mono" style="letter-spacing:0;font-weight:500;color:#8B90A0">checkout-service</span></div>
  <div style="position:absolute;top:84px;left:73px;width:320px;text-align:center">
    <div style="font-size:23px;font-weight:700;line-height:1.15">Error rate increase</div>
    <div style="font-size:14px;color:{MU};margin-top:4px">HTTP 500s for guest checkouts after v1.4.2</div>
  </div>
  <div style="position:absolute;top:156px;left:78px;width:310px;display:flex;flex-direction:column;gap:8px;font-size:15px;line-height:20px">
    <div><span style="font-size:12px;letter-spacing:.12em;font-weight:600;color:{MU}">ROOT CAUSE</span><br><span class="mono" style="font-size:13px">TypeError</span> in <span class="mono" style="font-size:13px">applyDiscount()</span> — missing discountCode</div>
    <div><span style="font-size:12px;letter-spacing:.12em;font-weight:600;color:{MU}">TRACKING ISSUE</span><br>{chip('Filed new','#6EE7A0','#0E2A1C')} <span style="color:{LINK}">fabulous-app #3</span></div>
    <div style="display:flex;gap:6px">{chip('Code fix · High','#F5C451','#3A2E0A')}{chip('From H1','#A9C2FF','#172E6E')}</div>
  </div>
  <div style="position:absolute;top:326px;left:83px;width:300px;display:flex;gap:12px">
    {btn(play,'Read aloud',TX,BG)}{btn(mic,'Reply','#1F4FD6',TX)}
  </div>
  <div class="foot" style="bottom:46px">swipe from edge → back</div>'''
files['U2a-Report.dc.html'] = doc('Report', scr(u2a,'Report detail with Read aloud and Reply buttons'))

# ---------- U2b Voice ----------
u2b = f'''
  <div class="hdr" style="top:52px"><span class="mono" style="letter-spacing:0;font-weight:500">checkout-service · conversation</span></div>
  <div style="position:absolute;top:96px;left:73px;width:320px;display:flex;flex-direction:column;gap:10px">
    <div style="align-self:flex-end;max-width:250px;padding:8px 14px;border-radius:16px 16px 4px 16px;background:#1A1E33;font-size:17px;line-height:1.3;color:#C9CDD6">Why not roll back?</div>
    <div style="font-size:19px;line-height:1.38">{{{{answer}}}}</div>
  </div>
  <div style="position:absolute;top:300px;left:0;right:0;display:flex;justify-content:center;align-items:center;gap:6px;height:46px">
    <sc-for list="{{{{bars}}}}" as="b" hint-placeholder-count="15"><div style="width:7px;height:{{{{b.h}}}}px;border-radius:4px;background:{{{{b.c}}}}"></div></sc-for>
  </div>
  <div style="position:absolute;bottom:52px;left:0;right:0;display:flex;flex-direction:column;align-items:center;gap:2px">
    <span style="font-size:17px;font-weight:600;color:{{{{color}}}}">{{{{label}}}}</span>
    <span style="font-size:14px;color:{MU}">tap = interrupt · put down = end</span>
  </div>'''
files['U2b-Voice.dc.html'] = doc('Conversation', scr(u2b,'Voice conversation with the agent about the report'),
  {"state":{"editor":"enum","options":["reading","listening","thinking","answering"],"default":"reading"}},
  """const s=this.props.state??'reading';
    const sh={reading:[10,22,34,18,40,28,44,26,36,20,30,14,24,12,8],answering:[12,26,30,20,38,24,40,30,34,18,28,16,22,14,10],listening:[6,8,12,18,26,34,40,44,40,34,26,18,12,8,6],thinking:Array(15).fill(8)};
    const col=s==='listening'?'#FFFFFF':'#2E7BFF';
    const lab={reading:'reading report · 1 of 3',listening:'listening…',thinking:'checking Dynatrace…',answering:'answering'};
    const ans={reading:'Guest checkouts return HTTP 500 since the v1.4.2 deploy. Root cause is in applyDiscount()…',answering:'Rollback of v1.4.2 works as a stop-gap, but the fix is a single guard in applyDiscount() — lower risk than reverting the release.',listening:'Rollback of v1.4.2 works as a stop-gap…',thinking:'Rollback of v1.4.2 works as a stop-gap…'};
    return {bars:sh[s].map(h=>({h,c:col})),color:col,label:lab[s],answer:ans[s]};""")

# ---------- U3 Routines ----------
def rrow(icon,name,sub,n,mx=3):
    w=int(110*n/mx)
    return f'<div class="row" style="height:64px"><span class="ic">{icon}</span><div style="flex:1;min-width:0"><div class="ttl">{name}</div><div style="display:flex;align-items:center;gap:8px;margin-top:4px"><span style="width:110px;height:5px;border-radius:3px;background:#1E2236;position:relative;display:inline-block"><span style="position:absolute;left:0;top:0;bottom:0;width:{w}px;border-radius:3px;background:#2E7BFF"></span></span><span class="sub" style="overflow:visible">{sub}</span></div></div><span class="mono" style="font-size:18px;font-weight:700">{n}</span></div>'
u3 = f'''
  <div class="hdr">ROUTINES</div>
  <div style="position:absolute;top:72px;left:0;right:0;text-align:center"><span style="font-size:40px;font-weight:700">6</span><span style="font-size:16px;color:{MU}"> runs in 24 h</span></div>
  <div class="list" style="top:130px">
    {rrow(check(),'Verify bugfix PRs','last 09:12 · ok',3)}
    {rrow(check(),'Daily deployment health','last 07:30 · ok',2)}
    {rrow(SPIN,'Dependency vulnerability scan','running · 4 min',1)}
  </div>
  <div class="foot">next: Daily deployment health · 07:30</div>
  {dots(NB,2)}'''
u3_un = f'''
  <div class="hdr">ROUTINES</div>
  <div style="position:absolute;top:150px;left:0;right:0;display:flex;flex-direction:column;align-items:center;gap:10px;text-align:center">
    {clock('#5B6178').replace('width="20" height="20"','width="48" height="48"')}
    <div style="font-size:20px;font-weight:600;color:{MU}">Not available yet</div>
    <div style="font-size:15px;color:#5B6178;width:300px;line-height:1.4">Bluebox doesn’t expose routines yet.<br>Everything else keeps working.</div>
  </div>
  <div class="foot" style="color:#5B6178">tracked as issue L1</div>
  {dots(NB,2)}'''
u3_both = f'<div style="position:absolute;inset:0;display:{{{{showOk}}}}">{u3}</div><div style="position:absolute;inset:0;display:{{{{showUn}}}}">{u3_un}</div>'
files['U3-Routines.dc.html'] = doc('Routines', scr(u3_both,'Bluebox routines: 6 runs in 24 hours, or unavailable'), {"state":{"editor":"enum","options":["ok","unavailable"],"default":"unavailable"}}, "const ok=(this.props.state??'unavailable')==='ok'; return {showOk: ok?'block':'none', showUn: ok?'none':'block'};")

# ---------- U4 Findings ----------
u4 = f'''
  <div class="hdr">FINDINGS <span class="cnt">7</span>{P_NEW('2 new')}</div>
  <div style="position:absolute;top:84px;left:68px;width:330px;box-sizing:border-box;padding:12px 14px;border-radius:14px;background:#12152A;border:1px solid #23273D">
    <div style="display:flex;justify-content:space-between;align-items:center"><span style="font-size:12px;letter-spacing:.12em;font-weight:600;color:{MU}">FINDING</span>{P_HIGH}</div>
    <div style="font-size:17px;font-weight:600;line-height:1.3;margin-top:6px">checkout-service: TypeError reading \'discountCode\' at applyDiscount (v1.4.2)</div>
    <div style="display:flex;justify-content:space-between;font-size:13px;color:{MU};margin-top:6px"><span>Error rate anomaly</span><span>2 d ago</span></div>
  </div>
  <div class="list" style="top:246px">
    {row(check(), 'Failure rate increase', 'cart-service · 7 h', P_RES)}
    {row(warn(AMB), 'Response time degradation', 'payments-api · 10 h', P_WARN)}
  </div>
  <div class="foot" style="bottom:58px;color:{GRN}">auto investigations: on</div>
  {dots(NB,3)}'''
files['U4-Findings.dc.html'] = doc('Findings', scr(u4,'Findings: featured high-severity finding and recent ones'))

# ---------- U5 Environment ----------
spark = "M0 34 L20 30 L40 33 L55 22 L70 31 L90 32 L100 36 L115 8 L130 18 L150 26 L170 24 L190 27 L210 30 L230 33 L250 34 L270 30 L285 12 L300 10"
kv = lambda k,v,c=TX: f'<div style="display:flex;justify-content:space-between;font-size:15px;height:26px;align-items:center"><span style="color:{MU}">{k}</span><span style="color:{c}">{v}</span></div>'
u5 = f'''
  <div class="hdr">ENVIRONMENT {chip('3 need attention','#F5C451','#3A2E0A')}</div>
  <div style="position:absolute;top:80px;left:0;right:0;text-align:center"><span style="font-size:50px;font-weight:700;letter-spacing:-.02em">1.9k</span><span style="font-size:16px;color:{MU}"> req/min · last hour</span></div>
  <div style="position:absolute;top:150px;left:98px;width:270px">
    {kv('Entities','3 of 60 need attention',AMB)}{kv('Services','3 of 17',AMB)}{kv('Kubernetes','43')}
  </div>
  <div style="position:absolute;top:244px;left:83px;width:300px">
    <div style="display:flex;justify-content:space-between;align-items:baseline"><span style="font-size:12px;letter-spacing:.12em;font-weight:600;color:{MU}">TELEMETRY</span><span><b style="font-size:22px">4,200</b> <span style="font-size:13px;color:{MU}">events/min</span></span></div>
    <svg viewBox="0 0 300 40" width="300" height="40" aria-hidden="true"><path d="{spark} L300 40 L0 40Z" fill="#172E6E"/><path d="{spark}" fill="none" stroke="{BLUE}" stroke-width="2"/></svg>
    <div style="display:flex;justify-content:space-between;font-size:13px;color:{MU};margin-top:2px"><span>last event: just now</span><span>sources 2 / 2</span></div>
  </div>
  {dots(NB,4)}'''
files['U5-Environment.dc.html'] = doc('Environment', scr(u5,'Environment: traffic, entities needing attention, telemetry'))

# ---------- U6 30 days ----------
issues=[7,8,5,6,5,7,6,5,8,6,7,5,6,9,7,6,5,8,6,7,5,6,8,7,6,5,7,9,6,8]
prs=[1,0,2,0,1,3,0,1,0,2,1,0,0,1,2,0,1,1,0,2,1,0,1,2,0,1,0,1,1,1]
def bars(vals, maxh, c, x0=0, w=8, gap=2):
    m=max(vals); out=''
    for i,v in enumerate(vals):
        h=max(2,round(maxh*v/m)); out+=f'<rect x="{x0+i*(w+gap)}" y="{maxh-h}" width="{w}" height="{h}" rx="2" fill="{c}"/>'
    return out
u6 = f'''
  <div class="hdr">LAST 30 DAYS</div>
  <div style="position:absolute;top:82px;left:83px;width:300px">
    <div style="display:flex;justify-content:space-between;align-items:baseline"><span style="font-size:15px;color:{MU}">Issues by Bluebox</span><span><b style="font-size:26px">956</b> <span style="font-size:13px;color:{GRN}">462 closed</span></span></div>
    <svg viewBox="0 0 300 60" width="300" height="60" aria-hidden="true">{bars(issues,60,BLUE)}</svg>
  </div>
  <div style="position:absolute;top:196px;left:83px;width:300px">
    <div style="display:flex;justify-content:space-between;align-items:baseline"><span style="font-size:15px;color:{MU}">PRs merged</span><span><b style="font-size:26px">24</b> <span style="font-size:13px;color:{MU}">1 open</span></span></div>
    <svg viewBox="0 0 300 50" width="300" height="50" aria-hidden="true">{bars(prs,50,GRN)}<rect x="{29*10-1}" y="0" width="10" height="50" fill="none" stroke="{TX}" stroke-width="1.5" rx="2"/></svg>
  </div>
  <div style="position:absolute;top:296px;left:0;right:0;text-align:center">
    <div class="mono" style="font-size:15px">today · 8 issues · 1 PR</div>
    <div style="font-size:14px;color:{MU};margin-top:4px">tilt → scrub days</div>
  </div>
  {dots(NB,5)}'''
files['U6-Month.dc.html'] = doc('30 days', scr(u6,'Last 30 days: issues and PRs'))

# ---------- G1 PRs ----------
g1rows = ''.join([
  row(check(), 'Guard missing discountCode', 'fabulous-app #4 · 2/2 · 14/14', chip('ready', '#6EE7A0', '#0E2A1C'), new=True),
  row(SPIN, 'Bump express 4.21', 'fabulous-app #5 · CI 9/14', ''),
  row(cross(), 'Cache discount rules', 'fabulous-app #2 · changes requested', ''),
  row(ring(), 'Retry on 429 in cart', 'fabulous-app #6 · draft', ''),
  row(check(), 'Renovate: lodash 4.17.21', 'fabulous-app #1 · awaiting review', chip('review', '#F5C451', '#3A2E0A')),
])
g1 = f'''
  <div class="hdr">PULL REQUESTS <span class="cnt">5</span></div>
  <div class="list">{g1rows}</div>
  <div class="foot">green → hold to merge</div>
  {dots(NG,0)}'''
files['G1-PRs.dc.html'] = doc('Pull requests', scr(g1,'PR list with CI and review status'))

# ---------- G2 Merge ----------
g2 = f'''
  <svg viewBox="0 0 466 466" width="466" height="466" style="position:absolute;inset:0" aria-hidden="true">
    <circle cx="233" cy="233" r="219" fill="none" stroke="#1E2236" stroke-width="14"/>
    <circle cx="233" cy="233" r="219" fill="none" stroke="{GRN}" stroke-width="14" stroke-linecap="round" stroke-dasharray="{{{{arc}}}} 1376" transform="rotate(-90 233 233)"/>
  </svg>
  <div class="hdr" style="top:58px;color:{GRN}"><span style="width:11px;height:11px;border-radius:50%;background:{GRN}"></span>READY TO MERGE</div>
  <div style="position:absolute;top:96px;left:63px;width:340px;text-align:center">
    <div class="mono" style="font-size:16px;color:{MU}">fabulous-app · #4</div>
    <div style="font-size:26px;font-weight:700;line-height:1.15;margin-top:2px">Guard missing discountCode</div>
    <div class="mono" style="font-size:15px;color:{MU};margin-top:4px"><span style="color:{GRN}">+12</span> <span style="color:{RED}">−2</span> · 1 file · risk: low</div>
  </div>
  <div style="position:absolute;top:212px;left:113px;width:240px;display:flex;flex-direction:column;gap:6px;font-size:17px">
    <div style="display:flex;align-items:center;gap:10px">{check()}<span>2/2 approvals</span></div>
    <div style="display:flex;align-items:center;gap:10px">{check()}<span>14/14 checks</span></div>
    <div style="display:flex;align-items:center;gap:10px">{check()}<span>no conflicts</span><span class="mono" style="margin-left:auto;font-size:13px;color:{MU}">a1f9c3e</span></div>
  </div>
  <div style="position:absolute;bottom:62px;left:0;right:0;text-align:center">
    <div style="font-size:17px;font-weight:600">hold 1.5 s → squash &amp; merge</div>
    <div style="font-size:14px;color:{MU};margin-top:2px">“summarize” → voice summary</div>
  </div>'''
files['G2-Merge.dc.html'] = doc('Merge', scr(g2,'PR ready to merge, hold the screen'),
  {"progress":{"editor":"range","default":0.6,"min":0,"max":1,"step":0.05}},
  "return {arc:Math.round(1376*(this.props.progress??0.6))};")

# ---------- G3 Issues ----------
g3rows = ''.join([
  row(warn(RED), 'applyDiscount() TypeError', 'fabulous-app #3 · by Bluebox · 2 d', chip('HIGH', '#F5C451', '#3A2E0A'), new=True),
  row(doc_ic(AMB), 'ADR: discount rules ownership', 'fabulous-app #7 · review ADR · 1 d', ''),
  row(doc_ic(MU), 'Logs missing on 3 services', 'fabulous-app #8 · by Bluebox · 3 d', ''),
  row(doc_ic(MU), 'Onboarding: dock docs', 'bluebox-cube #2 · 6 d', ''),
])
g3 = f'''
  <div class="hdr">ASSIGNED TO ME <span class="cnt">4</span></div>
  <div class="list">{g3rows}</div>
  <div class="foot">tap → read · hold → reply</div>
  {dots(NG,1)}'''
files['G3-Issues.dc.html'] = doc('Assigned to me', scr(g3,'Issues assigned to me'))

# ---------- States ----------
x1 = f'''
  <svg viewBox="0 0 466 466" width="466" height="466" style="position:absolute;inset:0" aria-hidden="true"><circle class="pulse" cx="233" cy="233" r="222" fill="none" stroke="{RED}" stroke-width="10"/></svg>
  <div class="hdr" style="top:62px;color:{RED}">PROBLEM · NOBODY ON IT</div>
  <div style="position:absolute;top:104px;left:63px;width:340px;text-align:center">
    <div class="mono" style="font-size:16px;color:{MU}">checkout-service · v1.4.2</div>
    <div style="font-size:30px;font-weight:700;line-height:1.15;margin-top:4px">Error rate 8.4%</div>
    <div style="font-size:17px;color:#C9CDD6;margin-top:10px;line-height:1.35">Investigation done.<br>Fix PR fabulous-app #4 waits for your review.</div>
  </div>
  <div style="position:absolute;top:300px;left:83px;width:300px;display:flex;gap:12px">
    {btn(doc_ic(BG).replace('stroke="'+BG+'"','stroke="'+BG+'"'),'Report',TX,BG)}{btn(mic,'Ask','#7F1D1D',TX)}
  </div>
  <div class="foot" style="bottom:52px">LED windows: red</div>'''
files['X1-Incident.dc.html'] = doc('Incident', scr(x1,'Incident overlays every screen'))

pause = f'<svg width="56" height="56" viewBox="0 0 56 56" aria-hidden="true"><circle cx="28" cy="28" r="26" fill="none" stroke="{AMB}" stroke-width="3"/><rect x="19" y="17" width="6" height="22" rx="2" fill="{AMB}"/><rect x="31" y="17" width="6" height="22" rx="2" fill="{AMB}"/></svg>'
x2 = f'''
  <div style="position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;text-align:center">
    {pause}
    <div style="font-size:26px;font-weight:700;color:{AMB}">Auto-merge paused</div>
    <div style="font-size:16px;color:#C9CDD6;width:300px;line-height:1.35">Bluebox still opens PRs, but each one waits for you.<br>Stand the cube up to resume.</div>
    <div class="mono" style="font-size:14px;color:{MU}">since 14:32 · 2 PRs waiting</div>
  </div>'''
files['X2-Paused.dc.html'] = doc('Paused', scr(x2,'Cube on its side: auto-merge paused'))

wifi = f'<svg width="60" height="48" viewBox="0 0 60 48" aria-hidden="true"><path d="M6 18a34 34 0 0 1 48 0M14 27a22 22 0 0 1 32 0M22 36a10 10 0 0 1 16 0" fill="none" stroke="{GREY}" stroke-width="4" stroke-linecap="round"/><path d="M8 44 52 4" stroke="{RED}" stroke-width="4" stroke-linecap="round"/></svg>'
x3 = f'''
  <div style="position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;text-align:center">
    {wifi}
    <div style="font-size:24px;font-weight:700">No connection</div>
    <div style="font-size:16px;color:{MU};width:300px;line-height:1.35">Last known state from 14:05 — may be stale.<br>Retrying in 20 s.</div>
    <div style="display:flex;gap:8px;align-items:center;font-size:14px;color:{MU};margin-top:6px">{SPIN}<span>Wi-Fi: HOME-5G · IoT Hub</span></div>
  </div>'''
files['X3-Offline.dc.html'] = doc('Offline', scr(x3,'No connection, last known state'))

def qr():
    import random; random.seed(7); cells=''
    n=21; sz=8
    F=[(0,0),(14,0),(0,14)]
    for y in range(n):
        for x in range(n):
            on=None
            for x0,y0 in F:
                if x0-1<=x<=x0+7 and y0-1<=y<=y0+7:
                    dx,dy=x-x0,y-y0
                    on = (0<=dx<=6 and 0<=dy<=6) and (dx in (0,6) or dy in (0,6) or (2<=dx<=4 and 2<=dy<=4))
                    break
            if on is None: on = random.random()<0.5
            if on: cells+=f'<rect x="{x*sz}" y="{y*sz}" width="{sz}" height="{sz}"/>'
    return f'<svg width="168" height="168" viewBox="-12 -12 192 192" aria-hidden="true"><rect x="-12" y="-12" width="192" height="192" rx="10" fill="#EEF0F5"/><g fill="#000020">{cells}</g></svg>'
x4 = f'''
  <div class="hdr" style="top:52px">{mono_b(22)}<span>STEP 1 / 3 · WI-FI</span></div>
  <div style="position:absolute;top:88px;left:0;right:0;display:flex;justify-content:center">{qr()}</div>
  <div style="position:absolute;top:272px;left:83px;width:300px;text-align:center">
    <div style="font-size:18px;font-weight:600">Scan with your phone camera</div>
    <div style="font-size:15px;color:{MU};line-height:1.35;margin-top:4px">your phone joins <span class="mono" style="color:{TX}">Bluebox-Cube-7F2A</span><br>and opens a page — pick home Wi-Fi</div>
  </div>
  <div class="foot" style="bottom:52px">no app needed · works on iPhone</div>'''
files['X4-Setup.dc.html'] = doc('Wi-Fi', scr(x4,'Step 1: QR code joins your phone to the cube network'))

x6 = f'''
  <div class="hdr" style="top:52px">{mono_b(22)}<span>STEP 2 / 3 · PAIRING</span></div>
  <div style="position:absolute;top:88px;left:0;right:0;display:flex;justify-content:center">{qr().replace('seed(7)','seed(3)')}</div>
  <div style="position:absolute;top:268px;left:83px;width:300px;text-align:center">
    <div class="mono" style="font-size:28px;font-weight:500;letter-spacing:.08em">K9Q3-7F2A</div>
    <div style="font-size:15px;color:{MU};line-height:1.35;margin-top:4px">cube.siwek.cloud/pair · sign in<br>GitHub App · Bluebox token · workspace</div>
  </div>
  <div class="foot" style="bottom:52px;display:flex;justify-content:center;gap:8px;align-items:center">{SPIN}<span>code valid 9:41</span></div>'''
files['X6-Pair.dc.html'] = doc('Pairing', scr(x6,'Step 2: QR and pairing code for your account'))


x8 = f'''
  <div class="hdr" style="top:52px">{mono_b(22)}<span>STEP 3 / 3 · OPTIONAL</span></div>
  <div style="position:absolute;top:96px;left:0;right:0;display:flex;justify-content:center">
    <svg width="72" height="72" viewBox="0 0 72 72" aria-hidden="true"><circle cx="36" cy="36" r="33" fill="none" stroke="#2E7BFF" stroke-width="3"/><path d="M22 44 L32 30 L42 38 L52 24" fill="none" stroke="#2E7BFF" stroke-width="4" stroke-linecap="round" stroke-linejoin="round"/></svg>
  </div>
  <div style="position:absolute;top:184px;left:73px;width:320px;text-align:center">
    <div style="font-size:21px;font-weight:700;line-height:1.2">Connect your Dynatrace?</div>
    <div style="font-size:15px;color:{MU};line-height:1.4;margin-top:8px">Adds findings, requests/min and telemetry.<br>Needs a read token in your own environment.</div>
  </div>
  <div style="position:absolute;top:318px;left:83px;width:300px;display:flex;gap:12px">
    {btn('','Skip','#12152A',TX)}{btn('','Connect','#1F4FD6',TX)}
  </div>
  <div class="foot" style="bottom:46px">you can do this later in settings</div>'''
files['X8-Dynatrace.dc.html'] = doc('Dynatrace', scr(x8,'Step 3, optional: connect your own Dynatrace environment'))

okrow_off = lambda t,sub: f'<div style="display:flex;align-items:center;gap:12px;height:40px">{ring()}<div><div style="font-size:17px;color:#8B90A0">{t}</div><div style="font-size:13px;color:#5B6178">{sub}</div></div></div>'
okrow = lambda t,sub: f'<div style="display:flex;align-items:center;gap:12px;height:40px">{check()}<div><div style="font-size:17px">{t}</div><div style="font-size:13px;color:{MU}">{sub}</div></div></div>'
x7 = f'''
  <div style="position:absolute;top:70px;left:0;right:0;text-align:center">
    <div style="font-size:30px;font-weight:700">Hi, Paweł</div>
    <div style="font-size:15px;color:{MU};margin-top:2px">this cube is yours</div>
  </div>
  <div style="position:absolute;top:140px;left:103px;width:270px;display:flex;flex-direction:column;gap:2px">
    {okrow('Wi-Fi','HOME-5G · −52 dBm')}{okrow('Azure IoT Hub','cube-7f2a · connected')}{okrow('GitHub','App in 3 repos')}{okrow('Bluebox','workspace fabulous-app')}{okrow_off('Dynatrace','not connected · optional')}
  </div>
  <div class="foot" style="bottom:56px">first sync…</div>'''
files['X7-Paired.dc.html'] = doc('Paired', scr(x7,'Paired: all connections working'))

x5 = f'''
  <div style="position:absolute;top:{{{{y}}}}px;left:{{{{x}}}}px;width:466px;text-align:center">
    <div style="font-size:64px;font-weight:300;letter-spacing:-.02em;color:#7A8BA8">14:32</div>
    <div style="display:flex;justify-content:center;gap:14px;margin-top:8px">
      <span style="width:10px;height:10px;border-radius:50%;background:#2F5FA8"></span>
      <span style="width:10px;height:10px;border-radius:50%;background:#7A6230"></span>
      <span style="width:10px;height:10px;border-radius:50%;background:#2A2F45"></span>
    </div>
  </div>
  <div style="position:absolute;bottom:56px;left:0;right:0;text-align:center;font-size:13px;color:#3A4A66">charging 84%</div>'''
files['X5-Ambient.dc.html'] = doc('Ambient', scr(x5,'Ambient mode on the dock, dimmed clock'),
  {"shift":{"editor":"range","default":0,"min":-8,"max":8,"step":1}},
  "const s=this.props.shift??0; return {x:s, y:166+s};")

for k,v in files.items():
    open(os.path.join(OUT,k),'w').write(v)
print(len(files))
