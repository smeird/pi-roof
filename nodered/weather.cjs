// Run on data with Node 22+. Only the named weather nodes are changed.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const endpoint = 'http://127.0.0.1:1880/flows';
const headers = {'Node-RED-API-Version':'v2', 'Node-RED-Deployment-Type':'nodes', 'Content-Type':'application/json'};
async function deploy(mode) {
  const config = await (await fetch(endpoint,{headers})).json();
  assert(config.rev && Array.isArray(config.flows));
  const before = JSON.stringify(config);
  const nodes = config.flows;
  const get = id => nodes.find(n=>n.id===id);
  const z = 'oc_tab_v1';
  assert.equal(get('oc_store_rain_v1').z,z);
  const broker = get('oc_mqtt_temp_v1').broker;
  const put = n => {
    const old = get(n.id);
    if (old) {
      assert(old.z===z && old.type===n.type);
      Object.assign(old,n);
    } else nodes.push({z,...n});
  };
  const fn = (id,name,x,y,func,...out)=>put({id,name,type:'function',x,y,func,outputs:1,wires:[out]});
  const mqtt = (id,name,x,y,topic,out)=>put({id,name,type:'mqtt in',x,y,topic,broker,qos:'0',datatype:'utf8',rap:false,rh:2,nl:false,inputs:0,wires:[[out]]});
  mqtt('roof_loop_v2','WeeWX live loop',150,1720,'roofweather/loop','roof_store_loop_v2');
  fn('roof_store_loop_v2','WeeWX readings',400,1720,body(loop));
  if (mode!=='source') update({get,put,fn,mqtt,broker});
  const changed=nodes.filter(n=>JSON.stringify(n)!==JSON.stringify(JSON.parse(before).flows.find(x=>x.id===n.id)));
  console.log('Changes',changed.map(n=>n.id));
  if (!changed.length || !['source','apply'].includes(mode)) return;
  const backup = require('node:os').homedir()+'/roof-before-'+Date.now()+'.json';
  fs.writeFileSync(backup,before,{mode:0o600,flag:'wx'});
  console.log('Backup',backup);
  const res = await fetch(endpoint,{method:'POST',headers,body:JSON.stringify(config)});
  assert.equal(res.status,200);
  const result = await (await fetch(endpoint,{headers})).json();
  for(const n of changed) assert.deepEqual(result.flows.find(x=>x.id===n.id),n);
  console.log('Verified revision',result.rev);
}
function body(f){return f.toString().slice(f.toString().indexOf('{')+1,-1).trim()}
function loop() {
  if(msg.retain) return null;
  let v;
  try { v=JSON.parse(msg.payload) } catch { return null }
  const t=Number(v?.dateTime)*1000;
  if(!Number.isFinite(t)||t>Date.now()||Date.now()-t>=30000||t<=flow.get('loop_v2')?.t) return null;
  const fields={temperature:v.outTemp_C, windSpeed:v.windSpeed_kph,windGust:v.windGust_kph,
    windDirection:v.windDir,pressure:v.pressure_mbar};
  const values={};
  for(const [k,r] of Object.entries(fields)) {
    if(typeof r!=='number' && !(typeof r==='string' && r.trim())) continue;
    if(!Number.isFinite(Number(r))) continue;
    values[k]=Number(r)/(['windSpeed','windGust'].includes(k)?3.6:1);
  }
  // Vantage LOOP1 can omit gust. Use the peak of measured wind over 30s.
  const history=(flow.get('wind_v2')||[]).filter(p=>p.t<t && t-p.t<30000);
  if(values.windSpeed>=0) {
    history.push({t,speed:values.windSpeed});
    values.windGust=Math.max(values.windGust??0,...history.map(p=>p.speed));
  }
  flow.set('wind_v2',history);
  flow.set('loop_v2',{t,values});
  return null;
}
if(require.main===module || process.argv[1]==='-') deploy(process.argv[2]).catch(e=>{console.error(e.message.slice(0,180));process.exitCode=1});
function solo() {
  const r=msg.payload?.LastReadings;
  const iso=String(r?.dataGMTTime).replaceAll('/','-').replace(' ','T')+'.000Z';
  const t=Date.parse(iso);
  const now=Date.now();
  const good=msg.statusCode===200 && Number.isFinite(t) && new Date(t).toISOString()===iso &&
    now>=t && now-t<30000 && Number.isInteger(r.rain) && r.rain>=0 &&
    ['Safe','Unsafe'].includes(r.rainSafe);
  const dry=good && r.rainSafe==='Safe' && r.rain>0;
  if(msg.req) {
    const reasons=[];
    if(!good) reasons.push('Solo missing, stale or invalid');
    else {
      if(!dry) reasons.push('Raining');
      if(r.cloudsSafe!=='Safe') reasons.push('Cloudy');
      if(r.lightSafe!=='Safe') reasons.push('Too Much Light');
      if(r.safe!==1) reasons.push('Solo unsafe');
    }
    msg.payload={timestamp_utc:good?iso:null,roof_status:{open_ok:reasons.length?0:1,reasons:reasons.join(', ')||'All Good'}};
    return msg;
  }
  const old=flow.get('solo_v2');
  if(!good || t<old?.t) {
    flow.set('solo_v2',{t:old?.t,values:{}});
    return null;
  }
  if(t===old?.t && dry) return null;
  const values={rainRate:dry?0:1,skyTemperature:r.clouds,humidity:r.hum,dewPoint:r.dewp,skyBrightness:r.light};
  // Solo can return -1% humidity and a 100 C dew point when its humidity channel is unavailable.
  if(!Number.isFinite(r.hum) || r.hum<0 || r.hum>100) delete values.humidity;
  if(!Number.isFinite(r.dewp) || r.dewp===100 || (Number.isFinite(r.temp) && r.dewp>r.temp+1))
    delete values.dewPoint;
  flow.set('solo_v2',{t,values});
  return null;
}
function sqm() {
  if(msg.retain) return null;
  const v=String(msg.payload).trim();
  if(!v || !Number.isFinite(Number(v))) return null;
  flow.set('sqm_v2',{t:Date.now(),values:{skyQuality:Number(v)}});
  return null;
}
function response() {
  const q=Object.fromEntries(Object.entries(msg.req.query||{}).map(([k,v])=>[k.toLowerCase(),v]));
  const key=String(q.sensorname||'').toLowerCase();
  const a=flow.get('solo_v2')||{}, w=flow.get('loop_v2')||{}, s=flow.get('sqm_v2')||{};
  const fields={};
  for(const [src,keys,desc] of [
    [a,['skyTemperature','dewPoint','humidity','skyBrightness','rainRate'],'AAG Solo'],
    [w,['temperature','windSpeed','windGust','windDirection','pressure'],'WeeWX live loop'],
    [s,['skyQuality'],'SQM live measurement']
  ]) for(const name of keys) fields[name.toLowerCase()]={v:src.values?.[name],t:src.t,desc};
  fields.rainrate.desc='AAG Solo rainSafe wet indicator (0 dry, 1 unsafe), not calibrated precipitation';
  const clamp=x=>Math.max(0,Math.min(100,x));
  const thermal=clamp((fields.temperature.v-fields.skytemperature.v-5)*100/17);
  const sqm=clamp((fields.skyquality.v-18)*100/3.5);
  const validCloud=[fields.temperature,fields.skytemperature,fields.skyquality].every(f=>Number.isFinite(f.v));
  fields.cloudcover={v:validCloud?100-0.9*thermal-0.1*sqm:NaN,t:Math.min(a.t,w.t,s.t),desc:'Thermal and SQM cloud estimate'};
  fields.windgust.desc='Peak live wind over 30s or higher reported gust (m/s)';
  const age=mode==='age';
  const k=mode==='property'?sensor:key;
  const entry=Object.hasOwn(fields,k)?fields[k]:null;
  const seconds=(Date.now()-entry?.t)/1000;
  const id=(global.get('alpaca_server_txn')||0)+1;
  global.set('alpaca_server_txn',id);
  const result={ClientTransactionID:Number(q.clienttransactionid)||0,ServerTransactionID:id,ErrorNumber:0,ErrorMessage:''};
  if(!entry) Object.assign(result,{ErrorNumber:1025,ErrorMessage:'Unknown sensor'});
  else if(mode==='description') result.Value=entry.desc;
  else if(!Number.isFinite(entry.v)||!Number.isFinite(seconds)||seconds<0||(!age&&seconds>=30))
    Object.assign(result,{ErrorNumber:1035,ErrorMessage:k+' missing, invalid or stale'});
  else result.Value=Number((age?seconds:entry.v).toFixed(3));
  msg.headers={'Content-Type':'application/json','Cache-Control':'no-store'};
  msg.payload=result;
  return msg;
}
function challenge(){
  if(msg.retain || !/^[a-f0-9]{16}$/.test(msg.payload)) return null;
  return {nonce:msg.payload,started:Date.now(),requestTimeout:3000};
}
function ready(){
  if(msg.statusCode!==200 || msg.payload?.ready!==true) return null;
  return {nonce:msg.nonce,started:msg.started,requestTimeout:3000};
}
function heartbeat(){
  const s=msg.payload;
  const t=Date.parse(s?.observedAtUtc), now=Date.now();
  if(msg.statusCode!==200 || s?.service!=='ready' || s.controlAvailability!=='available' ||
     s.faultLatch!=='clear' || !Number.isFinite(t) || now-t>8000 || t>now+1000 ||
     t<=context.get('last') || now-msg.started>=8000) return null;
  context.set('last',t);
  return {payload:msg.nonce,retain:false,qos:0};
}
function safetyInput(){
  if(msg.retain) return null;
  let p;
  try { p=JSON.parse(msg.payload) } catch { p=null }
  const now=Date.now();
  if(msg.topic==='Observatory/roof-esp/safety'){
    const flags=['dry','open','closed','known','enabled','power','armed','fault','trip','busy','recovery'];
    if(p?.v!==1 || !flags.every(k=>p[k]===0||p[k]===1) ||
       ![p.at,p.rain,p.reply].every(n=>Number.isSafeInteger(n)&&n>=0&&n<=p.at) ||
       p.at*1000-now>1000 || now-p.at*1000>=15000) {
      flow.set('roofSafety',null);
      return null;
    }
    // ESP reports whole UTC seconds. Allow one tick of clock lead, but
    // move all evidence earlier together, never renew a sample on receipt.
    if(p.at*1000>now) {
      p.at--;
      p.rain=Math.max(0,p.rain-1);
      p.reply=Math.max(0,p.reply-1);
    }
    if(p.at<=flow.get('roofSafety')?.at) return null;
    flow.set('roofSafety',Object.fromEntries(['at','rain','reply',...flags].map(k=>[k,p[k]])));
    return null;
  }
  if(msg.topic!=='Observatory/roof-esp/event'||!Number.isInteger(p?.uptime_ms)) return null;
  // A state transition supersedes the last periodic report immediately.
  if(p.event!=='STATE_SNAPSHOT') flow.set('roofSafety',null);
  if(typeof p.event!=='string'||
     !/^(AAG_UNSAFE_OR_STALE|TELINOX_LOST|CLOSE_REQUESTED|CLOSE_RETRY|CLOSE_COMPLETE|CLOSED_POWER_OFF|FAULT_LATCHED|FAULT_CLEARED_MANUALLY|FAULT_CLEAR_REJECTED|STOPPED|POWER_OFF|DISABLED|BOOT_REARMED|BOOT_REARM_BLOCKED|BOOT_REARM_NO_POWER|PROTECTION_RESET|OPEN_BLOCKED_PROTECTION|LIMIT_CONFLICT_STOPPED)$/.test(p.event)) return null;
  const events=flow.get('roofEvents')||[];
  const last=events.at(-1);
  if(last?.name===p.event && last.uptime===p.uptime_ms) return null;
  if(p.event==='CLOSE_REQUESTED') flow.set('roofCloseStart',p.uptime_ms);
  const start=flow.get('roofCloseStart');
  const elapsed=(p.uptime_ms-start)>>>0;
  const duration=p.event==='CLOSE_COMPLETE' && Number.isInteger(start) && elapsed<=90000 ? elapsed : null;
  if(['CLOSE_COMPLETE','STOPPED','POWER_OFF','DISABLED','FAULT_LATCHED'].includes(p.event)) flow.set('roofCloseStart',null);
  const entry={at:now,name:p.event,uptime:p.uptime_ms,duration};
  if(['TIMEOUT_OPEN','TIMEOUT_CLOSE','LIMITS_UNKNOWN','CLOSE_RECOVERY_EXHAUSTED','BOTH_LIMITS'].includes(p.fault))
    entry.code=p.fault;
  events.push(entry);
  flow.set('roofEvents',events.slice(-64));
  return null;
}
function safetyRead(){
  const solo=flow.get('solo_v2');
  msg.headers={'Cache-Control':'no-store','Content-Type':'application/json'};
  msg.payload={version:1,esp:flow.get('roofSafety')??null,solo:solo?.t??0,
    dry:solo?.values?.rainRate===0,events:flow.get('roofEvents')||[]};
  return msg;
}
function update({get,put,fn,mqtt,broker}){
  mqtt('roof_safety_in','ESP safety',140,1940,'Observatory/roof-esp/safety','roof_safety_store');
  mqtt('roof_event_in','Roof events',140,2000,'Observatory/roof-esp/event','roof_safety_store');
  get('roof_event_in').qos='1';
  fn('roof_safety_store','Recent ESP reports',410,1940,body(safetyInput));
  const url='/api/roof/safety';
  put({id:'roof_safety_get',type:'http in',name:'Roof safety',url,method:'get',upload:false,x:140,y:2070,wires:[['roof_safety_read']]});
  fn('roof_safety_read','Read protection evidence',420,2070,body(safetyRead),'roof_safety_out');
  put({id:'roof_safety_out',type:'http response',name:'JSON',x:660,y:2070,wires:[]});
  // The separate SQM flow registered these URLs first. It returned the
  // SQM timestamp for every sensor, even if the requested sensor was stale.
  for(const key of ['timesincelastupdate','sensordescription','skyquality']){
    const duplicate=get('sqm_http_'+key+'_v1'), owner=get('oc_http_'+key+'_v1');
    assert(duplicate.url===owner.url && owner.method==='get' && !owner.d);
    duplicate.d=true;
    owner.name='Observing conditions GET '+key;
  }
  const http=(id,name,x,y,url,out)=>put({id,type:'http request',name,x,y,method:'GET',url,
    ret:'obj',paytoqs:'ignore',tls:'',persist:false,authType:'',wires:[[out]]});
  assert.equal(get('1').url,'http://10.0.179.242/cgi-bin/cgiLastDataJSON');
  assert.equal(get('2').name,'Transform Data');
  get('2').func=body(solo);
  put({id:'roof_poll_v2',type:'inject',name:'Solo every 5s',props:[],repeat:'5',once:true,
    onceDelay:'1',x:140,y:1780,wires:[['roof_http_v2']]});
  http('roof_http_v2','Solo last readings',390,1780,get('1').url,'roof_solo_v2');
  fn('roof_solo_v2','Source UTC + rainSafe',640,1780,body(solo));
  get('oc_store_sqm_v1').func=body(sqm);
  Object.assign(get('oc_mqtt_sqm_v1'),{rap:false,rh:2});
  const poll=get('b68e84f52b9f2961');
  assert(poll.wires[0].includes('b12ec7966dd10966'));
  Object.assign(poll,{name:'SQM every 15s',repeat:'15',onceDelay:'2'});
  const sensors='skyquality skytemperature temperature dewpoint humidity rainrate windspeed windgust winddirection pressure skybrightness cloudcover'.split(' ');
  for(const sensor of [...sensors,'timesincelastupdate','sensordescription']){
    const n=get(sensor==='cloudcover'?'b63486a1d75b4bcd':'oc_fn_'+sensor+'_v1');
    assert.equal(n.z,'oc_tab_v1');
    const mode=sensor==='timesincelastupdate'?'age':sensor==='sensordescription'?'description':'property';
    n.func="const mode='"+mode+"',sensor='"+sensor+"';\n"+body(response);
  }
  const base='Observatory/roof-esp/watchdog/', service='https://telinox-live.smeird.com:32445';
  mqtt('roof_nonce_v2','Roof challenge',130,1860,base+'challenge','roof_validate_v2');
  fn('roof_validate_v2','Live only',320,1860,body(challenge),'roof_ready_v2');
  http('roof_ready_v2','Telinox readiness',520,1860,service+'/health/ready','roof_gate_v2');
  fn('roof_gate_v2','Require ready',730,1860,body(ready),'roof_status_v2');
  http('roof_status_v2','Control status',930,1860,service+'/api/v1/status','roof_check_v2');
  fn('roof_check_v2','Fresh, no fault',1120,1860,body(heartbeat),'roof_reply_v2');
  put({id:'roof_reply_v2',type:'mqtt out',broker,name:'Nonretained reply',topic:base+'response',
    qos:'0',retain:'false',x:1340,y:1860,wires:[]});
}
module.exports={loop,solo,sqm,response,challenge,ready,heartbeat,body,safetyInput,safetyRead};
