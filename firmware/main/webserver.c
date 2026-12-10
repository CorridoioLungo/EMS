/*
 * webserver.c - Server web: pagina principale (stato, prese, eventi, parametri, simulazione),
 * pagina /wifi per scegliere la rete di casa, API JSON (/api/state, /api/settings,
 * /api/loads, /api/sim, /api/wifi...) e reindirizzamento "captive portal" quando
 * il telefono è collegato alla rete della scheda. Le pagine HTML sono qui sotto
 * come stringhe, così non serve un file system.
 */

#include "webserver.h"
#include "lang.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "config.h"
#include "controller.h"
#include "meter.h"
#include "mqtt_manager.h"
#include "power_log.h"
#include "relay.h"
#include "settings.h"
#include "ui_pages.h"
#include "wifi.h"

static const char *TAG = "WEB";
static httpd_handle_t server = NULL;

// ---------------------------------------------------------------------------
// Pagina principale (stato aggiornato ogni secondo da /api/state)
// ---------------------------------------------------------------------------
static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang=" TR("it", "en") "><head><meta charset=utf-8>"
"<meta name=viewport content='width=device-width,initial-scale=1'><title>EMS</title><style>"
"body{font-family:system-ui,sans-serif;margin:0;padding:12px;background:#f4f5f7;color:#222;max-width:820px}"
"h1{font-size:20px;margin:4px 0 12px}h2{font-size:15px;margin:0 0 8px}"
".card{background:#fff;border-radius:10px;padding:12px;margin-bottom:12px;box-shadow:0 1px 3px #0002}"
".row{display:flex;gap:10px;flex-wrap:wrap}.kpi{flex:1;min-width:120px}"
".kpi b{display:block;font-size:24px}.kpi span{font-size:12px;color:#666}"
".imp{color:#c0392b}.exp{color:#1e8449}.st{font-weight:600}"
"button{padding:5px 10px;margin:1px;border:1px solid #aaa;border-radius:6px;background:#fff;cursor:pointer}"
"button.sel{background:#2c3e50;color:#fff;border-color:#2c3e50}"
"table{width:100%;border-collapse:collapse;font-size:13px}td,th{padding:4px;border-bottom:1px solid #eee;text-align:left}"
"input[type=number]{width:70px}input[type=text]{width:140px}label{display:inline-block;margin:3px 10px 3px 0}"
".on{color:#1e8449;font-weight:600}.off{color:#888}.idle{color:#d35400;font-weight:600}.prb{color:#2471a3;font-weight:600}"
"</style></head><body><a href=/wifi style='float:right;margin-top:6px;font-size:14px'>" TR("Rete WiFi", "WiFi network") "</a><h1>EMS KC868-A6</h1>"
"<div class=card><div class=row>"
"<div class=kpi><span>" TR("Rete", "Grid") "</span><b id=grid>-</b><span id=gridl></span></div>"
"<div class=kpi><span>" TR("Fotovoltaico", "Solar PV") "</span><b id=pv>-</b></div>"
"<div class=kpi><span>" TR("Consumo casa", "House load") "</span><b id=house>-</b></div></div>"
"<div>" TR("Stato", "State") ": <span class=st id=status>-</span> &middot; <span id=info></span></div></div>"
"<div class=card><h2>" TR("Prese", "Outlets") "</h2><table><thead><tr><th>" TR("Pr.", "Pr.") "</th><th>" TR("Presa", "Outlet") "</th><th>"
TR("Stato", "State") "</th><th>" TR("Potenza", "Power") "</th><th>" TR("Modalità", "Mode") "</th><th></th></tr></thead>"
"<tbody id=loads></tbody></table></div>"
"<div class=card><h2>" TR("Eventi", "Events") "</h2><table id=log></table></div>"
"<div class=card><h2>" TR("Configura prese", "Outlet setup") "</h2><table><thead><tr><th>" TR("Relè", "Relay") "</th><th>"
TR("Usata", "In use") "</th><th>" TR("Nome", "Name") "</th><th>" TR("Priorità (1 = più importante)", "Priority (1 = most important)") "</th></tr></thead>"
"<tbody id=cfg></tbody></table><button onclick=saveLoads()>" TR("Salva prese", "Save outlets") "</button></div>"
"<div class=card><h2>" TR("Simulazione (prove al banco)", "Simulation (bench tests)") "</h2>"
"<label><input type=checkbox id=sim_en> " TR("attiva", "on") "</label>"
"<label>" TR("FV", "PV") " <input type=number id=sim_pv step=100> W</label>"
"<label>" TR("Casa (senza prese)", "House (without outlets)") " <input type=number id=sim_house step=100> W</label>"
"<table><thead><tr><th>" TR("Relè", "Relay") "</th><th>" TR("Potenza reale del carico", "Real power of the load") "</th><th>"
TR("Non assorbe", "Not drawing") "</th></tr></thead><tbody id=simt></tbody></table>"
"<button onclick=saveSim()>" TR("Applica", "Apply") "</button></div>"
"<div class=card><h2>" TR("Parametri", "Parameters") "</h2><div id=params></div>"
"<button onclick=saveParams()>" TR("Salva", "Save") "</button><button onclick=resetParams()>" TR("Ripristina default", "Restore defaults") "</button></div>"
"<div class=card><h2>Display</h2><span id=disp_st></span> "
"<button id=disp_on onclick=disp(1)>" TR("Acceso", "On") "</button><button id=disp_off onclick=disp(0)>" TR("Spento", "Off") "</button>"
"<p style='font-size:13px;color:#666'>" TR("Durante la configurazione del WiFi il display si accende comunque.", "During WiFi setup the display turns on anyway.") "</p></div>"
"<div class=card><h2>Blackout</h2><div id=pw_st style='font-size:13px'></div>"
"<table><thead><tr><th>" TR("Inizio", "Start") "</th><th>" TR("Fine", "End") "</th><th>" TR("Durata", "Duration") "</th></tr></thead><tbody id=pw></tbody></table>"
"<button onclick=clearPower()>" TR("Cancella storico", "Clear history") "</button></div>"
"<div class=card><h2>MQTT / Home Assistant</h2>"
"<div>" TR("Stato", "State") ": <span id=mq_st>-</span> &middot; " TR("dispositivo", "device") " <code id=mq_id></code></div>"
"<label>Broker <input type=text id=mq_uri style='width:220px' placeholder='mqtt://192.168.1.10'></label>"
"<label>" TR("Utente", "User") " <input type=text id=mq_user></label>"
"<label>Password <input type=password id=mq_pass style='width:140px'></label>"
"<label style='font-size:13px'><input type=checkbox id=mq_nopass> " TR("nessuna password", "no password") "</label><br>"
"<button onclick=saveMqtt()>" TR("Salva e collega", "Save and connect") "</button>"
"<p style='font-size:13px;color:#666'>"
TR("Broker vuoto = MQTT spento. Con Home Assistant: componente aggiuntivo "
   "Mosquitto, poi qui mqtt://&lt;indirizzo di Home Assistant&gt; con un utente di Home Assistant. "
   "Il dispositivo compare da solo in Impostazioni &rarr; Dispositivi.",
   "Empty broker = MQTT off. With Home Assistant: install the Mosquitto add-on, "
   "then enter mqtt://&lt;Home Assistant address&gt; here with a Home Assistant user. "
   "The device appears by itself in Settings &rarr; Devices.") "</p>"
"<p style='font-size:13px'><b>" TR("Plancia delle prese per Home Assistant", "Outlet dashboard for Home Assistant") "</b>: "
"<button onclick=copyDash()>" TR("Copia plancia", "Copy dashboard") "</button> "
"<a href='/ha/dashboard.yaml' download='prese_dashboard.yaml'>" TR("scarica", "download") "</a> <span id=dash_st></span><br>"
TR("In Home Assistant: Impostazioni &rarr; Plance &rarr; Aggiungi plancia &rarr; Nuova plancia da zero; aprila, "
   "matita &rarr; menu a tre puntini &rarr; Editor di configurazione grezza, incolla e salva.",
   "In Home Assistant: Settings &rarr; Dashboards &rarr; Add dashboard &rarr; New dashboard from scratch; open it, "
   "pencil &rarr; three-dot menu &rarr; Raw configuration editor, paste and save.") "</p>"
"<textarea id=dash_txt readonly style='position:absolute;left:-9999px'></textarea></div>"
"<div class=card><h2>" TR("Misuratori", "Meters") "</h2><div id=meters></div>"
"<p style='font-size:13px'>" TR("Cambio ID Modbus (con un solo misuratore collegato): da ", "Change Modbus ID (with only one meter connected): from ")
"<input type=number id=id_from value=1 min=1 max=247> " TR("a", "to") " <input type=number id=id_to value=2 min=1 max=247> "
"<button onclick=changeId()>" TR("Cambia", "Change") "</button></p></div>"
"<script>"
"const N=6;let P=[],first=true;"
"const $=id=>document.getElementById(id);"
"const esc=t=>String(t).replace(/[&<>\"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;'}[c]));"
"function w(v){return v==null?'-':Math.round(v)+' W'}"
"function post(u,b){return fetch(u,{method:'POST',body:new URLSearchParams(b)}).then(r=>r.text())}"
"function mode(i,m){post('/api/load',{id:i+1,mode:m}).then(load)}"
"function forget(i){post('/api/load/forget',{id:i+1}).then(load)}"
"function saveLoads(){let b={};for(let i=1;i<=N;i++){b['e'+i]=$('e'+i).checked?1:0;b['n'+i]=$('n'+i).value;b['p'+i]=$('p'+i).value}"
"post('/api/loads',b).then(()=>{first=true;load()})}"
"function saveSim(){let b={enabled:$('sim_en').checked?1:0,pv:$('sim_pv').value,house:$('sim_house').value};"
"for(let i=1;i<=N;i++){b['w'+i]=$('sw'+i).value;b['i'+i]=$('si'+i).checked?1:0}post('/api/sim',b).then(()=>{first=true;load()})}"
"function saveParams(){let b={};P.forEach(p=>b[p[0]]=$('p_'+p[0]).value);post('/api/settings',b).then(()=>{first=true;load()})}"
"function resetParams(){if(confirm('" TR("Ripristinare i parametri di default?", "Restore the default parameters?") "'))post('/api/settings/reset',{}).then(()=>{first=true;load()})}"
"function saveMqtt(){let b={uri:$('mq_uri').value.trim(),user:$('mq_user').value};if($('mq_pass').value)b.pass=$('mq_pass').value;"
"if($('mq_nopass').checked)b.pass='';post('/api/mqtt',b).then(t=>{$('mq_pass').value='';$('mq_nopass').checked=false;alert(t);first=true;load()})}"
"fetch('/ha/dashboard.yaml').then(r=>r.text()).then(t=>$('dash_txt').value=t);"
"function copyDash(){const t=$('dash_txt');if(!t.value)return;t.select();"
"const ok=document.execCommand('copy');$('dash_st').textContent=ok?'" TR("copiata", "copied") "':'" TR("copia non riuscita: usa scarica", "copy failed: use download") "'}"
"function disp(o){post('/api/display',{on:o}).then(load)}"
"function clearPower(){if(confirm('" TR("Cancellare lo storico dei blackout?", "Clear the outage history?") "'))fetch('/api/power/clear',{method:'POST'}).then(power)}"
"function dur(s){return s==null?'?':s<60?s+' s':s<3600?Math.floor(s/60)+' min':Math.floor(s/3600)+' h '+Math.floor(s%3600/60)+' min'}"
"function when(t){return t==null?'?':new Date(t*1000).toLocaleString()}"
"function power(){fetch('/api/power').then(r=>r.json()).then(p=>{"
"const R={battery_ok:'" TR("orologio con pila OK", "clock with battery OK") "',running:'" TR("orologio OK (pila non ancora provata)", "clock OK (battery not yet tested)") "',"
"stopped:'" TR("orologio senza pila: inizio con errore fino a 60 s", "clock without battery: start accurate to 60 s") "',absent:'" TR("orologio non trovato", "clock not found") "'};"
"$('pw_st').textContent=R[p.rtc]+(p.time_valid?'':' · " TR("ora non ancora valida (serve internet)", "time not valid yet (needs internet)") "');"
"$('pw').innerHTML=p.events.length?p.events.map(e=>'<tr><td>'+when(e.start)+(e.start!=null&&e.flags&8?' (±1 min)':'')+'</td><td>'+"
"(e.flags&2?'" TR("in attesa dell’ora", "waiting for the time") "':when(e.end))+'</td><td>'+dur(e.duration_s)+'</td></tr>').join(''):"
"'<tr><td colspan=3>" TR("Nessun blackout registrato", "No outage recorded") "</td></tr>'})}"
"function changeId(){post('/api/meter_id',{from:$('id_from').value,to:$('id_to').value}).then(t=>alert(t))}"
"function stato(l){if(!l.enabled)return '<span class=off>" TR("non usata", "not used") "</span>';"
"if(l.probing)return '<span class=prb>" TR("PROVA", "TEST") "</span>';if(l.on)return '<span class=on>" TR("ACCESA", "ON") "</span>'+(l.learn?' (" TR("misura", "measuring") ")':'');"
"if(l.idle)return '<span class=idle>" TR("non assorbe", "not drawing") "</span> ('+Math.ceil(l.idle_s/60)+' min)';"
"return '<span class=off>" TR("spenta", "off") "</span>'+(l.wait_s>0?' (" TR("pronta tra", "ready in") " '+Math.ceil(l.wait_s/60)+' min)':'')}"
"function load(){fetch('/api/state').then(r=>r.json()).then(s=>{"
"const g=s.meter.grid_w;$('grid').textContent=w(g);$('grid').className=g>0?'imp':'exp';"
"$('gridl').textContent=g==null?'':(g>0?'" TR("prelievo", "import") "':'" TR("immissione", "export") "');"
"$('pv').textContent=w(s.meter.pv_w);$('house').textContent=w(s.meter.house_w);"
"$('status').textContent=s.ctrl.status;const c=s.ctrl;"
"$('info').textContent=(c.next>=0?'" TR("prossima", "next") ": '+c.loads[c.next].name+' ('+c.on_timer+' s)':'')+"
"(c.off_timer?' · " TR("prelievo da", "importing for") " '+c.off_timer+' s':'')+' · uptime '+Math.floor(s.uptime/60)+' min';"
"const ord=c.loads.map((l,i)=>[l,i]).sort((a,b)=>(b[0].enabled-a[0].enabled)||(a[0].priority-b[0].priority));"
"$('loads').innerHTML=ord.map(([l,i])=>{const M=['AUTO','OFF','ON'];"
"return '<tr><td>'+(l.enabled?l.priority:'')+'</td><td>'+esc(l.name)+'</td><td>'+stato(l)+'</td><td>'+"
"(l.learned?l.power+' W':(l.enabled?'" TR("da misurare", "not measured") "':''))+'</td><td>'+(l.enabled?M.map((m,k)=>'<button class='+(l.mode==k?'sel':'')+' onclick=mode('+i+','+k+')>'+m+'</button>').join(''):'')+"
"'</td><td>'+(l.enabled&&l.learned?'<button onclick=forget('+i+')>" TR("Rimisura", "Re-measure") "</button>':'')+'</td></tr>'}).join('');"
"$('log').innerHTML=c.log.map(e=>'<tr><td>'+Math.floor(e.t/60)+':'+String(e.t%60).padStart(2,'0')+'</td><td>'+esc(e.m)+'</td></tr>').join('');"
"const nr='" TR("non risponde", "no answer") "',mo=x=>'OK'+(x?' ('+x+')':'');"
"$('meters').innerHTML='" TR("Rete", "Grid") " (ID 1): '+(s.meter.grid_ok?mo(s.meter.grid_model):nr)+' &middot; " TR("FV", "PV") " (ID 2): '+(s.meter.pv_ok?mo(s.meter.pv_model):nr)+"
"'<br>" TR("Tensione", "Voltage") " '+s.meter.v.toFixed(1)+' V &middot; " TR("Importata", "Imported") " '+s.meter.imp_kwh.toFixed(2)+' kWh &middot; "
TR("Esportata", "Exported") " '+s.meter.exp_kwh.toFixed(2)+' kWh &middot; " TR("FV", "PV") " '+s.meter.pv_kwh.toFixed(2)+' kWh';"
"const q=s.mqtt;$('mq_st').innerHTML=!q.uri?'<span class=off>" TR("spento (nessun broker)", "off (no broker)") "</span>':q.connected?'<span class=on>" TR("collegato", "connected") "</span>':"
"'<span class=imp>" TR("non collegato", "not connected") "</span>'+(q.error?' ('+esc(q.error)+')':'');$('mq_id').textContent=q.id;"
"$('disp_st').textContent='';$('disp_on').className=s.display?'sel':'';$('disp_off').className=s.display?'':'sel';"
"if(first){first=false;power();const p=s.settings;P=s.params;"
"$('mq_uri').value=q.uri;$('mq_user').value=q.user;$('mq_pass').placeholder=q.has_pass?'(" TR("invariata", "unchanged") ")':'';"
"$('params').innerHTML=P.map(x=>'<label>'+x[1]+' <input type=number id=p_'+x[0]+' value='+p[x[0]]+'> '+x[2]+'</label>').join('<br>');"
"$('cfg').innerHTML=c.loads.map((l,i)=>'<tr><td>'+(i+1)+'</td><td><input type=checkbox id=e'+(i+1)+(l.enabled?' checked':'')+'></td>'+"
"'<td><input type=text maxlength=19 id=n'+(i+1)+' value=\"'+esc(l.name)+'\"></td><td><input type=number min=1 max=6 id=p'+(i+1)+' value='+l.priority+'></td></tr>').join('');"
"$('sim_en').checked=p.sim;$('sim_pv').value=s.sim.pv;$('sim_house').value=s.sim.house;"
"$('simt').innerHTML=s.sim.w.map((v,i)=>'<tr><td>'+(i+1)+' '+esc(c.loads[i].name)+'</td><td><input type=number step=100 id=sw'+(i+1)+' value='+v+'> W</td>'+"
"'<td><input type=checkbox id=si'+(i+1)+(s.sim.idle[i]?' checked':'')+'></td></tr>').join('')}"
"})}load();setInterval(load,1000);setInterval(power,30000);"
"</script></body></html>";

// ---------------------------------------------------------------------------
// Pagina della rete WiFi (si apre da sola sul telefono in configurazione)
// ---------------------------------------------------------------------------
static const char WIFI_HTML[] =
"<!DOCTYPE html><html lang=" TR("it", "en") "><head><meta charset=utf-8>"
"<meta name=viewport content='width=device-width,initial-scale=1'><title>EMS - " TR("rete WiFi", "WiFi network") "</title><style>"
"body{font-family:system-ui,sans-serif;margin:0;padding:12px;background:#f4f5f7;color:#222;max-width:520px}"
"h1{font-size:20px;margin:4px 0 12px}h2{font-size:15px;margin:0 0 8px}"
".card{background:#fff;border-radius:10px;padding:12px;margin-bottom:12px;box-shadow:0 1px 3px #0002}"
".net{display:flex;justify-content:space-between;width:100%;text-align:left;padding:10px;margin:0 0 4px;border:1px solid #ddd;border-radius:8px;background:#fff;font-size:15px}"
".net.sel{border-color:#2c3e50;background:#eaf0f6}"
"input[type=text],input[type=password]{width:100%;box-sizing:border-box;padding:9px;font-size:15px;margin:4px 0 8px;border:1px solid #bbb;border-radius:6px}"
"button{padding:8px 14px;border:1px solid #aaa;border-radius:6px;background:#fff;font-size:15px}"
"button.go{background:#2c3e50;color:#fff;border-color:#2c3e50;width:100%}"
".ok{color:#1e8449;font-weight:600}.err{color:#c0392b}.muted{color:#777;font-size:13px}"
"</style></head><body><h1>EMS &middot; " TR("rete WiFi", "WiFi network") "</h1>"
"<div class=card id=cur>&nbsp;</div>"
"<div class=card><h2>" TR("Scegli la rete di casa", "Choose your home network") "</h2><div id=list class=muted>" TR("Cerco le reti", "Looking for networks") "&hellip;</div>"
"<button onclick=scan()>" TR("Cerca di nuovo", "Search again") "</button>"
"<p><label>" TR("Rete", "Network") "<input type=text id=ssid maxlength=32 autocomplete=off></label>"
"<label>Password<input type=password id=pw maxlength=64></label>"
"<label class=muted><input type=checkbox onclick=\"pw.type=this.checked?'text':'password'\"> " TR("mostra password", "show password") "</label></p>"
"<button class=go onclick=go()>" TR("Collega", "Connect") "</button><p id=msg></p></div>"
"<p class=muted><a href=/>" TR("Pagina principale", "Main page") "</a></p>"
"<script>"
"const $=id=>document.getElementById(id),S=['','" TR("In configurazione", "Setup") "','" TR("Collegamento", "Connecting") "','" TR("Collegata", "Connected") "'];let sent=false,fails=0,ap='';"
"const esc=t=>String(t).replace(/[&<>\"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;'}[c]));"
"function scan(){$('list').textContent='" TR("Cerco le reti", "Looking for networks") "…';fetch('/api/wifi/scan').then(r=>r.json()).then(l=>{"
"if(!l.length){$('list').textContent='" TR("Nessuna rete trovata", "No network found") "';return}"
"$('list').innerHTML=l.map(n=>'<button class=net data-s=\"'+esc(n.ssid)+'\"><span>'+esc(n.ssid)+(n.open?'':' &#128274;')+'</span><span class=muted>'+'▂▄▆█'.slice(0,n.bars)+'</span></button>').join('');"
"document.querySelectorAll('.net').forEach(b=>b.onclick=()=>{$('ssid').value=b.dataset.s;document.querySelectorAll('.net').forEach(x=>x.classList.toggle('sel',x==b));$('pw').focus()})"
"}).catch(()=>{$('list').textContent='" TR("Ricerca non riuscita, riprova", "Search failed, try again") "'})}"
"function go(){const s=$('ssid').value.trim(),p=$('pw').value;"
"if(!s){$('msg').innerHTML='<span class=err>" TR("Scegli una rete", "Choose a network") "</span>';return}"
"if(p&&p.length<8){$('msg').innerHTML='<span class=err>" TR("La password ha almeno 8 caratteri", "The password has at least 8 characters") "</span>';return}"
"fetch('/api/wifi',{method:'POST',body:new URLSearchParams({ssid:s,pass:p})}).then(r=>r.ok?r.text():r.text().then(t=>{throw t}))"
".then(()=>{sent=true;$('msg').innerHTML='" TR("Collegamento a", "Connecting to") " <b>'+esc(s)+'</b>&hellip; "
TR("ci vogliono fino a 40 s. Se il telefono perde la rete ", "this takes up to 40 s. If the phone loses the network ") "'+esc(ap)+'"
TR(" l\\'indirizzo nuovo compare anche sul display.", " the new address is also shown on the display.") "'})"
".catch(e=>{$('msg').innerHTML='<span class=err>'+esc(e)+'</span>'})}"
"function poll(){fetch('/api/wifi/status').then(r=>r.json()).then(s=>{fails=0;ap=s.ap;"
"let h=s.connected?'" TR("Collegata a", "Connected to") " <b>'+esc(s.ssid)+'</b><br>" TR("Indirizzo", "Address") " <b>'+s.ip+'</b>':"
"(s.has?'" TR("Non collegata a", "Not connected to") " <b>'+esc(s.ssid)+'</b>':'" TR("Nessuna rete di casa configurata", "No home network set up") "');"
"if(s.state)h+='<br><span class=muted>" TR("Rete della scheda", "Board network") ": '+esc(s.ap)+' ('+S[s.state].toLowerCase()+')</span>';$('cur').innerHTML=h;"
"if(sent&&s.state==3){$('msg').innerHTML='<span class=ok>" TR("Collegata a", "Connected to") " '+esc(s.ssid)+'</span><br>"
TR("Ricollega il telefono alla rete di casa, poi apri", "Reconnect the phone to your home network, then open")
" <a href=\"http://'+s.ip+'/\">http://'+s.ip+'</a>.<br><span class=muted>" TR("La rete", "The network") " '+esc(s.ap)+' "
TR("si spegne tra un minuto.", "turns off in a minute.") "</span>';sent=false}"
"else if(sent&&s.state==1&&s.error){$('msg').innerHTML='<span class=err>" TR("Non riesco a collegarmi", "Cannot connect") ": '+esc(s.error)+'. "
TR("Controlla la password e riprova.", "Check the password and try again.") "</span>';sent=false}"
"}).catch(()=>{if(sent&&++fails==3)$('msg').innerHTML+='<br><span class=muted>"
TR("Il telefono non vede più la scheda: se si è collegata alla rete di casa l\\'indirizzo è sul display.",
   "The phone no longer sees the board: if it joined your home network, the address is on the display.") "</span>'})}"
"scan();poll();setInterval(poll,1500);"
"</script></body></html>";

// ---------------------------------------------------------------------------

static int read_body(httpd_req_t *req, char *buf, size_t size)
{
    int total = 0;
    while (total < (int)size - 1 && total < req->content_len) {
        int r = httpd_req_recv(req, buf + total, size - 1 - total);
        if (r <= 0) return -1;
        total += r;
    }
    buf[total] = 0;
    return total;
}

static bool param_int(const char *body, const char *key, int *out)
{
    char val[16];
    if (httpd_query_key_value(body, key, val, sizeof(val)) != ESP_OK) return false;
    *out = atoi(val);
    return true;
}

// Decodifica application/x-www-form-urlencoded ('+' = spazio, %XX)
static void url_decode(char *s)
{
    char *o = s;
    for (char *p = s; *p; p++) {
        if (*p == '+') {
            *o++ = ' ';
        } else if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) {
            char hex[3] = { p[1], p[2], 0 };
            *o++ = (char)strtol(hex, NULL, 16);
            p += 2;
        } else {
            *o++ = *p;
        }
    }
    *o = 0;
}

// Nome di una presa: decodificato, senza caratteri che rompono JSON/HTML, troncato in UTF-8
static bool param_name(const char *body, const char *key, char *out, size_t size)
{
    char raw[96];
    if (httpd_query_key_value(body, key, raw, sizeof(raw)) != ESP_OK) return false;
    url_decode(raw);
    size_t n = 0;
    for (char *p = raw; *p && n < size - 1; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == '"' || c == '\\' || c == '<' || c == '>' || c == '&') c = ' ';
        out[n++] = (char)c;
    }
    // se il troncamento ha spezzato un carattere UTF-8, toglie la sequenza incompleta
    size_t start = n;
    while (start > 0 && ((unsigned char)out[start - 1] & 0xC0) == 0x80) start--;
    if (start > 0 && ((unsigned char)out[start - 1] & 0x80)) {
        unsigned char lead = (unsigned char)out[start - 1];
        size_t need = (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : (lead & 0xF8) == 0xF0 ? 4 : 1;
        if (n - (start - 1) < need) n = start - 1;
    }
    out[n] = 0;
    while (n > 0 && out[n - 1] == ' ') out[--n] = 0;
    return n > 0;
}

// ---------------------------------------------------------------------------
// Captive portal: chi è collegato alla rete della scheda finisce sulla pagina /wifi
// ---------------------------------------------------------------------------
static bool from_setup_ap(httpd_req_t *req, wifi_setup_info_t *w)
{
    wifi_get_setup_info(w);
    if (w->state == WIFI_SETUP_OFF) return false;
    char host[64];
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) return true;
    char *colon = strchr(host, ':');
    if (colon) *colon = 0;
    // sulla rete di casa si usa l'IP della scheda: niente reindirizzamento
    return !(w->sta_connected && strcmp(host, w->ip) == 0);
}

static esp_err_t redirect_to_setup(httpd_req_t *req, const wifi_setup_info_t *w)
{
    char loc[48];
    snprintf(loc, sizeof(loc), "http://%s/wifi", w->ap_ip);
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", loc);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t not_found_handler(httpd_req_t *req, httpd_err_code_t err)
{
    wifi_setup_info_t w;
    if (from_setup_ap(req, &w)) return redirect_to_setup(req, &w);
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, TR("Pagina non trovata", "Page not found"));
    return ESP_FAIL;
}

static esp_err_t wifi_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, WIFI_HTML, sizeof(WIFI_HTML) - 1);
}

// Stringa JSON con escape (i nomi delle reti possono contenere di tutto)
static size_t json_str(char *out, size_t size, const char *s)
{
    size_t n = 0;
    if (n < size) out[n++] = '"';
    for (; *s && n + 7 < size; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = (char)c; }
        else if (c < 0x20) n += snprintf(out + n, size - n, "\\u%04x", c);
        else out[n++] = (char)c;
    }
    if (n < size) out[n++] = '"';
    out[n < size ? n : size - 1] = 0;
    return n;
}

static esp_err_t wifi_status_handler(httpd_req_t *req)
{
    wifi_setup_info_t w;
    wifi_get_setup_info(&w);
    char ssid[80], ap[80], err[80], buf[384];
    json_str(ssid, sizeof(ssid), w.ssid);
    json_str(ap, sizeof(ap), w.ap_ssid);
    json_str(err, sizeof(err), w.error);
    snprintf(buf, sizeof(buf),
             "{\"state\":%d,\"has\":%s,\"connected\":%s,\"ip\":\"%s\",\"ssid\":%s,\"ap\":%s,\"clients\":%d,\"error\":%s}",
             w.state, w.has_credentials ? "true" : "false", w.sta_connected ? "true" : "false",
             w.ip, ssid, ap, w.clients, err);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, buf);
}

static esp_err_t wifi_scan_handler(httpd_req_t *req)
{
    const int max = 20;
    wifi_ap_record_t *ap = calloc(max, sizeof(wifi_ap_record_t));
    char *buf = malloc(2048);
    if (!ap || !buf) {
        free(ap);
        free(buf);
        return httpd_resp_send_500(req);
    }
    int n = wifi_scan(ap, max);
    size_t len = 0;
    buf[len++] = '[';
    for (int i = 0; i < n && len < 1900; i++) {
        char name[80];
        json_str(name, sizeof(name), (const char *)ap[i].ssid);
        int rssi = ap[i].rssi;
        int bars = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -75 ? 2 : 1;
        len += snprintf(buf + len, 2048 - len, "%s{\"ssid\":%s,\"rssi\":%d,\"bars\":%d,\"open\":%s}",
                        i ? "," : "", name, rssi, bars, ap[i].authmode == WIFI_AUTH_OPEN ? "true" : "false");
    }
    buf[len++] = ']';
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t r = httpd_resp_send(req, buf, len);
    free(ap);
    free(buf);
    return r;
}

// Valore di un campo del form, decodificato (password: tutti i caratteri ammessi)
static bool param_str(const char *body, const char *key, char *out, size_t size)
{
    char raw[200];
    if (httpd_query_key_value(body, key, raw, sizeof(raw)) != ESP_OK) return false;
    url_decode(raw);
    if (strlen(raw) >= size) return false;
    strcpy(out, raw);
    return true;
}

static esp_err_t wifi_set_handler(httpd_req_t *req)
{
    char body[512], ssid[40], pass[72];
    if (read_body(req, body, sizeof(body)) < 0) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body");
    if (!param_str(body, "ssid", ssid, 33) || !ssid[0]) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, TR("Nome della rete non valido", "Invalid network name"));
    }
    if (!param_str(body, "pass", pass, 65)) pass[0] = 0;
    if (wifi_set_credentials(ssid, pass) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, TR("Password non valida (8-64 caratteri)", "Invalid password (8-64 characters)"));
    }
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t index_handler(httpd_req_t *req)
{
    wifi_setup_info_t w;
    if (from_setup_ap(req, &w) && !w.sta_connected) return redirect_to_setup(req, &w);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, INDEX_HTML, sizeof(INDEX_HTML) - 1);
}

static void json_float(char *buf, size_t size, float v)
{
    if (isnan(v)) snprintf(buf, size, "null");
    else snprintf(buf, size, "%.1f", v);
}

static esp_err_t state_handler(httpd_req_t *req)
{
    meter_data_t m;
    controller_status_t *c = malloc(sizeof(controller_status_t));
    settings_t s;
    meter_sim_t sim;
    const size_t size = 6144;
    char *buf = malloc(size);
    if (!buf || !c) {
        free(buf);
        free(c);
        return httpd_resp_send_500(req);
    }
    meter_get(&m);
    controller_get(c);
    settings_get(&s);
    meter_sim_get(&sim);

    size_t n = 0;
#define OUT(...) do { if (n < size) n += snprintf(buf + n, size - n, __VA_ARGS__); } while (0)

    char grid[16], pv[16], house[16];
    json_float(grid, sizeof(grid), c->measure_ok ? m.grid_w : NAN);
    json_float(pv, sizeof(pv), m.pv_ok ? m.pv_w : NAN);
    json_float(house, sizeof(house), c->measure_ok ? m.house_w : NAN);

    OUT("{\"uptime\":%lld,\"display\":%s,", (long long)(esp_timer_get_time() / 1000000),
        ui_display_get() ? "true" : "false");
    OUT("\"meter\":{\"sim\":%s,\"grid_ok\":%s,\"pv_ok\":%s,\"grid_w\":%s,\"pv_w\":%s,\"house_w\":%s,"
        "\"v\":%.1f,\"imp_kwh\":%.3f,\"exp_kwh\":%.3f,\"pv_kwh\":%.3f,\"errors\":%lu,"
        "\"grid_model\":\"%s\",\"pv_model\":\"%s\"},",
        m.sim ? "true" : "false", m.grid_ok ? "true" : "false", m.pv_ok ? "true" : "false",
        grid, pv, house, m.voltage, m.grid_import_kwh, m.grid_export_kwh, m.pv_kwh, (unsigned long)m.errors,
        meter_model_name(m.grid_model), meter_model_name(m.pv_model));
    OUT("\"ctrl\":{\"status\":\"%s\",\"shedding\":%s,\"next\":%d,\"on_timer\":%d,\"off_timer\":%d,\"loads\":[",
        c->status, c->shedding ? "true" : "false", c->next_candidate, c->on_timer_s, c->off_timer_s);
    for (int i = 0; i < LOAD_COUNT; i++) {
        const load_status_t *l = &c->load[i];
        OUT("%s{\"name\":\"%s\",\"enabled\":%s,\"priority\":%d,\"mode\":%d,\"on\":%s,\"idle\":%s,\"idle_s\":%d,"
            "\"power\":%d,\"learned\":%s,\"probing\":%s,\"learn\":%d,\"since\":%d,\"delta\":%d,\"wait_s\":%d}",
            i ? "," : "", l->name, l->enabled ? "true" : "false", l->priority, l->mode,
            l->on ? "true" : "false", l->idle ? "true" : "false", l->idle_remaining_s, l->power_w,
            l->learned ? "true" : "false", l->probing ? "true" : "false", l->learn, l->since_s, l->last_delta_w, l->wait_on_s);
    }
    OUT("],\"log\":[");
    for (int i = 0; i < c->log_count; i++) {
        OUT("%s{\"t\":%lld,\"m\":\"%s\"}", i ? "," : "", (long long)c->log[i].t_s, c->log[i].msg);
    }
    OUT("]},\"settings\":{");
    for (int i = 0; i < settings_param_count; i++) {
        OUT("\"%s\":%d,", settings_params[i].key, settings_param_get(&s, i));
    }
    OUT("\"sim\":%s},\"params\":[", s.sim_enabled ? "true" : "false");
    for (int i = 0; i < settings_param_count; i++) {
        const settings_param_t *p = &settings_params[i];
        OUT("%s[\"%s\",\"%s\",\"%s\"]", i ? "," : "", p->key, p->name, p->unit);
    }
    mqtt_info_t mq;
    mqtt_manager_get_info(&mq);
    char uri[200], user[100];
    json_str(uri, sizeof(uri), mq.uri);
    json_str(user, sizeof(user), mq.user);
    OUT("],\"mqtt\":{\"uri\":%s,\"user\":%s,\"has_pass\":%s,\"connected\":%s,\"id\":\"%s\",\"error\":\"%s\"},",
        uri, user, mq.has_pass ? "true" : "false", mq.connected ? "true" : "false", mq.device_id, mq.error);
    OUT("\"sim\":{\"pv\":%d,\"house\":%d,\"w\":[", sim.pv_w, sim.house_w);
    for (int i = 0; i < LOAD_COUNT; i++) OUT("%s%d", i ? "," : "", sim.load_w[i]);
    OUT("],\"idle\":[");
    for (int i = 0; i < LOAD_COUNT; i++) OUT("%s%s", i ? "," : "", sim.load_idle[i] ? "true" : "false");
    OUT("]}}");
#undef OUT

    httpd_resp_set_type(req, "application/json");
    esp_err_t r = httpd_resp_send(req, buf, n < size ? n : size - 1);
    free(buf);
    free(c);
    return r;
}

static esp_err_t load_mode_handler(httpd_req_t *req)
{
    char body[64];
    int id, mode;
    if (read_body(req, body, sizeof(body)) < 0 || !param_int(body, "id", &id) || !param_int(body, "mode", &mode)
        || id < 1 || id > LOAD_COUNT || mode < LOAD_MODE_AUTO || mode > LOAD_MODE_ON) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, TR("id/mode non validi", "invalid id/mode"));
    }
    settings_t s;
    settings_get(&s);
    s.load[id - 1].mode = (uint8_t)mode;
    settings_set(&s);
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t load_forget_handler(httpd_req_t *req)
{
    char body[32];
    int id;
    if (read_body(req, body, sizeof(body)) < 0 || !param_int(body, "id", &id) || id < 1 || id > LOAD_COUNT) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, TR("id non valido", "invalid id"));
    }
    controller_forget_load(id - 1);
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t loads_config_handler(httpd_req_t *req)
{
    char body[768];
    if (read_body(req, body, sizeof(body)) < 0) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body");
    settings_t s;
    settings_get(&s);
    for (int i = 0; i < LOAD_COUNT; i++) {
        char key[4];
        int v;
        snprintf(key, sizeof(key), "e%d", i + 1);
        if (param_int(body, key, &v)) s.load[i].enabled = v != 0;
        snprintf(key, sizeof(key), "p%d", i + 1);
        if (param_int(body, key, &v) && v >= 1 && v <= LOAD_COUNT) s.load[i].priority = (uint8_t)v;
        snprintf(key, sizeof(key), "n%d", i + 1);
        char name[LOAD_NAME_LEN];
        if (param_name(body, key, name, sizeof(name))) strcpy(s.load[i].name, name);
    }
    settings_set(&s);
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t settings_handler(httpd_req_t *req)
{
    char body[512];
    if (read_body(req, body, sizeof(body)) < 0) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body");
    settings_t s;
    settings_get(&s);
    int v;
    for (int i = 0; i < settings_param_count; i++) {   // limiti nella tabella di settings.c
        if (param_int(body, settings_params[i].key, &v)) settings_param_set(&s, i, v);
    }
    settings_set(&s);
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t settings_reset_handler(httpd_req_t *req)
{
    settings_reset();
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t sim_handler(httpd_req_t *req)
{
    char body[384];
    if (read_body(req, body, sizeof(body)) < 0) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body");
    meter_sim_t sim;
    meter_sim_get(&sim);
    int v;
    if (param_int(body, "pv", &v) && v >= 0) sim.pv_w = v;
    if (param_int(body, "house", &v) && v >= 0) sim.house_w = v;
    for (int i = 0; i < LOAD_COUNT; i++) {
        char key[4];
        snprintf(key, sizeof(key), "w%d", i + 1);
        if (param_int(body, key, &v) && v >= 0) sim.load_w[i] = v;
        snprintf(key, sizeof(key), "i%d", i + 1);
        if (param_int(body, key, &v)) sim.load_idle[i] = v != 0;
    }
    meter_sim_set(&sim);
    if (param_int(body, "enabled", &v)) {
        settings_t s;
        settings_get(&s);
        bool leaving = s.sim_enabled && v == 0;
        s.sim_enabled = v != 0;
        settings_set(&s);
        if (leaving) {
            // le potenze misurate in simulazione non valgono per i carichi veri
            settings_forget_all_power();
            ESP_LOGI(TAG, "Simulazione disattivata: potenze misurate azzerate");
        }
    }
    return httpd_resp_sendstr(req, "OK");
}

// Broker MQTT: uri vuoto = MQTT spento; pass assente = password invariata
static esp_err_t mqtt_set_handler(httpd_req_t *req)
{
    char body[512], uri[128], user[64], pass[64];
    if (read_body(req, body, sizeof(body)) < 0) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body");
    if (!param_str(body, "uri", uri, sizeof(uri))) uri[0] = 0;
    if (!param_str(body, "user", user, sizeof(user))) user[0] = 0;
    bool keep_pass = !param_str(body, "pass", pass, sizeof(pass));
    if (uri[0] && strncmp(uri, "mqtt://", 7) != 0 && strncmp(uri, "mqtts://", 8) != 0) {
        return httpd_resp_sendstr(req, TR("Il broker deve iniziare con mqtt:// (es. mqtt://192.168.1.10)", "The broker must start with mqtt:// (e.g. mqtt://192.168.1.10)"));
    }
    if (mqtt_manager_set_config(uri, user, keep_pass ? NULL : pass) != ESP_OK) {
        return httpd_resp_sendstr(req, TR("Impostazioni MQTT non salvate", "MQTT settings not saved"));
    }
    return httpd_resp_sendstr(req, uri[0] ? TR("Salvato: mi collego al broker", "Saved: connecting to the broker") : TR("MQTT spento", "MQTT off"));
}

static esp_err_t display_handler(httpd_req_t *req)
{
    char body[32];
    int on;
    if (read_body(req, body, sizeof(body)) < 0 || !param_int(body, "on", &on)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "on=0/1");
    }
    ui_display_set(on != 0);
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t power_handler(httpd_req_t *req)
{
    static char buf[2048];   // il server web ha un solo task: nessun accesso concorrente
    power_log_json_list(buf, sizeof(buf));
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, buf);
}

// Plancia di Home Assistant inclusa nel firmware (EMBED_TXTFILES: termina con uno 0 in più)
static esp_err_t dashboard_handler(httpd_req_t *req)
{
    extern const char dash_it_start[] asm("_binary_prese_dashboard_yaml_start");
    extern const char dash_it_end[] asm("_binary_prese_dashboard_yaml_end");
    extern const char dash_en_start[] asm("_binary_prese_dashboard_en_yaml_start");
    extern const char dash_en_end[] asm("_binary_prese_dashboard_en_yaml_end");
    const char *start = EMS_LANG_EN ? dash_en_start : dash_it_start;
    const char *end = EMS_LANG_EN ? dash_en_end : dash_it_end;
    httpd_resp_set_type(req, "text/yaml; charset=utf-8");
    return httpd_resp_send(req, start, end - start - 1);
}

static esp_err_t power_clear_handler(httpd_req_t *req)
{
    power_log_clear();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t meter_id_handler(httpd_req_t *req)
{
    char body[64];
    int from, to;
    if (read_body(req, body, sizeof(body)) < 0 || !param_int(body, "from", &from) || !param_int(body, "to", &to)
        || from < 1 || from > 247 || to < 1 || to > 247) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, TR("ID non validi (1-247)", "Invalid IDs (1-247)"));
    }
    esp_err_t r = meter_change_id((uint8_t)from, (uint8_t)to);
    return httpd_resp_sendstr(req, r == ESP_OK ? TR("ID cambiato", "ID changed")
        : r == ESP_ERR_NOT_SUPPORTED ? TR("DAC1100: cambia l'ID dal menu del misuratore", "DAC1100: change the ID from the meter's menu")
        : TR("Il misuratore non ha risposto", "The meter did not answer"));
}

esp_err_t webserver_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 20;
    config.lru_purge_enable = true;   // i telefoni in configurazione aprono molte connessioni
    config.stack_size = 8192;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Avvio server HTTP fallito");
        return ESP_FAIL;
    }
    const httpd_uri_t uris[] = {
        { .uri = "/",                   .method = HTTP_GET,  .handler = index_handler },
        { .uri = "/api/state",          .method = HTTP_GET,  .handler = state_handler },
        { .uri = "/api/load",           .method = HTTP_POST, .handler = load_mode_handler },
        { .uri = "/api/load/forget",    .method = HTTP_POST, .handler = load_forget_handler },
        { .uri = "/api/loads",          .method = HTTP_POST, .handler = loads_config_handler },
        { .uri = "/api/settings",       .method = HTTP_POST, .handler = settings_handler },
        { .uri = "/api/settings/reset", .method = HTTP_POST, .handler = settings_reset_handler },
        { .uri = "/api/sim",            .method = HTTP_POST, .handler = sim_handler },
        { .uri = "/api/meter_id",       .method = HTTP_POST, .handler = meter_id_handler },
        { .uri = "/api/mqtt",           .method = HTTP_POST, .handler = mqtt_set_handler },
        { .uri = "/api/display",        .method = HTTP_POST, .handler = display_handler },
        { .uri = "/api/power",          .method = HTTP_GET,  .handler = power_handler },
        { .uri = "/api/power/clear",    .method = HTTP_POST, .handler = power_clear_handler },
        { .uri = "/ha/dashboard.yaml",  .method = HTTP_GET,  .handler = dashboard_handler },
        { .uri = "/wifi",               .method = HTTP_GET,  .handler = wifi_page_handler },
        { .uri = "/api/wifi/status",    .method = HTTP_GET,  .handler = wifi_status_handler },
        { .uri = "/api/wifi/scan",      .method = HTTP_GET,  .handler = wifi_scan_handler },
        { .uri = "/api/wifi",           .method = HTTP_POST, .handler = wifi_set_handler },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(server, &uris[i]);
    }
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, not_found_handler);
    ESP_LOGI(TAG, "Server HTTP avviato");
    return ESP_OK;
}
