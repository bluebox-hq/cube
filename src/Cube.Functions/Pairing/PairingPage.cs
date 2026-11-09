using System.Net;
using System.Text.RegularExpressions;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Azure.Functions.Worker;

namespace Cube.Functions.Pairing;

/// <summary>
/// The page the cube's QR code opens on the phone (step 2/3). Served behind App Service
/// authentication, so only a signed-in owner reaches it; it posts to <c>PairingClaim</c>
/// from the same origin. Secrets typed here go straight to the claim and never into a URL.
/// </summary>
public sealed partial class PairingPage
{
    [Function("PairingPage")]
    public static IActionResult Get([HttpTrigger(AuthorizationLevel.Anonymous, "get", Route = "pair")] HttpRequest request)
    {
        var code = request.Query["code"].ToString();
        return new ContentResult { Content = Render(code), ContentType = "text/html; charset=utf-8", StatusCode = 200 };
    }

    /// <summary>Only a well-formed pairing code is pre-filled; anything else is dropped, never echoed.</summary>
    public static string Render(string? code)
    {
        var safeCode = code is not null && CodePattern().IsMatch(code) ? code.ToUpperInvariant() : string.Empty;
        return Template.Replace("{{code}}", WebUtility.HtmlEncode(safeCode), StringComparison.Ordinal);
    }

    [GeneratedRegex("^[A-Za-z0-9]{3}-?[A-Za-z0-9]{3}$")]
    private static partial Regex CodePattern();

    private const string Template = """
        <!doctype html>
        <html lang="en">
        <head>
        <meta charset="utf-8">
        <meta name="viewport" content="width=device-width, initial-scale=1">
        <title>Pair your cube</title>
        <style>
        body{margin:0;padding:24px;background:#000020;color:#EEF0F5;font-family:Inter,system-ui,sans-serif}
        h1{font-size:22px;margin:0 0 4px}p{color:#8B90A0;font-size:14px;line-height:1.4}
        label{display:block;margin:14px 0 4px;color:#8B90A0;font-size:13px;letter-spacing:.06em;text-transform:uppercase}
        input{width:100%;box-sizing:border-box;padding:12px;border:1px solid #1E2236;border-radius:10px;background:#12152A;color:#EEF0F5;font-size:16px}
        input.code{font-family:ui-monospace,monospace;letter-spacing:.12em;text-transform:uppercase}
        button{margin-top:22px;width:100%;padding:14px;border:0;border-radius:29px;background:#1F4FD6;color:#fff;font-size:17px;font-weight:600}
        button:disabled{opacity:.5}
        .ok{color:#6EE7A0}.err{color:#FF7A7A}
        details{margin-top:18px;color:#8B90A0;font-size:14px}summary{cursor:pointer}
        </style>
        </head>
        <body>
        <h1>Pair your cube</h1>
        <p>Step 2 of 3. Tokens are stored in your own Key Vault; the cube never sees them.</p>
        <form id="f">
          <label for="code">Code on the cube</label>
          <input id="code" class="code" value="{{code}}" placeholder="XXX-XXX" maxlength="7" autocomplete="off" required>
          <p id="defaults"></p>
          <div id="bbreq">
            <label for="token">Bluebox access token</label>
            <input id="token" type="password" autocomplete="off" required>
          </div>
          <div id="ghreq">
            <label for="login">Your GitHub login</label>
            <input id="login" autocomplete="username" required>
            <label for="inst">GitHub App installation id</label>
            <input id="inst" inputmode="numeric" pattern="[0-9]+" required>
          </div>
          <details id="more"><summary>Bluebox workspace (optional)</summary>
            <label for="wsid">Workspace id</label><input id="wsid">
            <label for="wsname">Workspace name</label><input id="wsname">
          </details>
          <button id="go">Pair</button>
          <p id="out"></p>
        </form>
        <section id="cc">
          <h1 style="margin-top:32px">Connect Claude Code</h1>
          <p>Your Claude Code sessions on the cube: working, waiting for you, done. The hook sends the state, the project folder name and tool names only; never prompts, commands or code.</p>
          <p id="ccstate"></p>
          <button id="ccgo" type="button">Connect Claude Code</button>
          <div id="ccshow" hidden>
            <label for="cctoken">Hook token (shown once)</label><input id="cctoken" readonly>
            <label for="ccurl">Events URL</label><input id="ccurl" readonly>
            <p>Put both in <code>~/.config/bluebox-cube/hook.env</code> as <code>CUBE_HOOK_TOKEN=…</code> and <code>CUBE_HOOK_URL=…</code>, then install the hook from <code>docs/hooks</code>.</p>
          </div>
          <button id="ccoff" type="button" hidden style="background:#7F1D1D">Revoke</button>
          <p id="ccout"></p>
        </section>
        <script>
        const f=document.getElementById('f'),out=document.getElementById('out'),go=document.getElementById('go');
        const el=id=>document.getElementById(id);
        // Fields the cloud already has from installation move into "Override" and stop being required.
        fetch('/api/pair/defaults').then(r=>r.ok?r.json():null).then(d=>{
          if(!d||(!d.blueboxToken&&!d.gitHub))return;
          const parts=[];
          if(d.blueboxToken){parts.push('the Bluebox token');el('more').append(el('bbreq'));el('token').required=false;}
          if(d.gitHub){parts.push('GitHub @'+d.gitHubLogin);el('more').append(el('ghreq'));el('login').required=false;el('inst').required=false;}
          el('more').querySelector('summary').textContent='Override the cloud defaults (optional)';
          el('defaults').textContent='This cloud was installed with '+parts.join(' and ')+(d.workspaceName?' (workspace '+d.workspaceName+')':'')+'. Only the code is needed.';
        }).catch(()=>{});
        f.addEventListener('submit',async e=>{
          e.preventDefault();go.disabled=true;out.className='';out.textContent='Pairing…';
          const v=id=>document.getElementById(id).value.trim();
          const body={code:v('code').toUpperCase()};
          if(v('token'))body.blueboxToken=v('token');if(v('login'))body.gitHubLogin=v('login');if(v('inst'))body.gitHubInstallationId=Number(v('inst'));
          if(v('wsid'))body.blueboxWorkspaceId=v('wsid');if(v('wsname'))body.blueboxWorkspaceName=v('wsname');
          const plain=s=>s===401||s===403?'Your sign-in has expired. Reload this page, sign in and pair again.'
            :s>=500?'The cloud could not finish pairing (HTTP '+s+'). Wait a minute and try again.'
            :'The cloud did not accept the request (HTTP '+s+'). Check the fields and try again.';
          try{
            const r=await fetch('/api/pair/claim',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body),redirect:'manual'});
            // An expired sign-in makes App Service authentication redirect to the sign-in page instead of answering.
            if(r.type==='opaqueredirect'||r.status===0||r.redirected||!(r.headers.get('content-type')||'').includes('application/json')){
              out.className='err';out.textContent=plain(401);go.disabled=false;return;}
            const j=await r.json().catch(()=>({}));
            if(r.ok&&j.deviceId){out.className='ok';out.textContent='Paired '+j.deviceId+'. Look at the cube.'+(j.warning?' '+j.warning:'');f.reset();}
            else{out.className='err';out.textContent=j.error||plain(r.ok?500:r.status);go.disabled=false;}
          }catch(err){out.className='err';out.textContent='Could not reach the cloud. Check your connection and try again.';go.disabled=false;}
        });
        // Connect Claude Code (ADR 0007). The token is shown once and never stored in the page.
        const cc='/api/agents/claude-code/token',ccout=el('ccout');
        const ccView=d=>{el('ccstate').textContent=d&&d.connected?'Connected'+(d.lastEventAt?', last event '+new Date(d.lastEventAt).toLocaleString():', no event yet')+'.':'Not connected.';
          el('ccgo').textContent=d&&d.connected?'Replace the token':'Connect Claude Code';el('ccoff').hidden=!(d&&d.connected);};
        fetch(cc).then(r=>r.ok?r.json():null).then(ccView).catch(()=>{});
        const ccSend=async m=>{ccout.className='';ccout.textContent='…';
          try{const r=await fetch(cc,{method:m,headers:{'X-Cube-Request':'1'},redirect:'manual'});const j=await r.json().catch(()=>({}));
            if(!r.ok){ccout.className='err';ccout.textContent=j.error||'The cloud refused (HTTP '+r.status+'). Reload and sign in again.';return;}
            ccout.textContent='';ccView(j);el('ccshow').hidden=!j.token;if(j.token){el('cctoken').value=j.token;el('ccurl').value=j.url;}
          }catch(err){ccout.className='err';ccout.textContent='Could not reach the cloud.';}};
        el('ccgo').addEventListener('click',()=>ccSend('POST'));
        el('ccoff').addEventListener('click',()=>{if(confirm('Revoke the hook token? Claude Code sessions disappear from the cube.'))ccSend('DELETE');});
        </script>
        </body>
        </html>
        """;
}
