const {body,loop,solo,response,challenge,ready,heartbeat,sqm}=require('../nodered/weather.cjs');
const assert=require('node:assert/strict');
const store=new Map();
const run=(f,msg,mode,sensor)=>Function('msg','flow','global','context','mode','sensor',body(f))(msg,store,store,store,mode,sensor);
const now=Date.now(), ts=new Date(now).toISOString().slice(0,19).replaceAll('-','/').replace('T',' ');
const read=(name,mode='property')=>run(response,{req:{query:{sensorname:name}}},mode,name).payload;
assert(read('rainrate').ErrorNumber);
const rain=(flag,t=ts)=>run(solo,{statusCode:200,payload:{LastReadings:{dataGMTTime:t,rain:4500,rainSafe:flag,safe:0,clouds:-10}}});
rain('Safe'); assert.equal(read('rainrate').Value,0);
assert(read('RainRate','age').Value<2);
assert(read('other','age').ErrorNumber);
rain('Unsafe'); rain('Safe'); assert.equal(read('rainrate').Value,1);
run(loop,{payload:JSON.stringify({dateTime:now/1000,windSpeed_kph:'18',outTemp_C:10})});
assert.equal(read('windgust').Value,5);
run(loop,{retain:true,payload:JSON.stringify({dateTime:now/1000,windSpeed_kph:0})});
assert.equal(read('windspeed').Value,5);
run(sqm,{payload:20});assert(Number.isFinite(read('cloudcover').Value));
store.get('loop_v2').t-=60000;
assert(read('windspeed').ErrorNumber && read('cloudcover').ErrorNumber);
assert(read('windSpeed','age').Value>=60);
rain('Safe','2001/01/01 00:00:00'); assert(read('rainrate').ErrorNumber);
const nonce='abcd1234abcd1234';
assert(!run(challenge,{payload:nonce,retain:true}));
const c=run(challenge,{payload:nonce});
assert(!run(ready,{...c,statusCode:200,payload:{ready:false}}));
const good={...c,statusCode:200,payload:{service:'ready',controlAvailability:'available',faultLatch:'clear',observedAtUtc:new Date().toISOString()}};
assert(!run(heartbeat,{...good,payload:{...good.payload,faultLatch:'fault'}}));
assert.equal(run(heartbeat,good).payload,nonce);
assert(!run(heartbeat,good));

const {safetyInput,safetyRead}=require('../nodered/weather.cjs');
const packet={at:Math.floor(now/1000),rain:Math.floor(now/1000)-2,reply:Math.floor(now/1000)-4,
  v:1,dry:1,open:0,closed:1,known:1,enabled:1,power:0,armed:0,fault:0,trip:0,busy:0,recovery:0};
const publish=(suffix,data,retain=false)=>run(safetyInput,{topic:'Observatory/roof-esp/'+suffix,payload:JSON.stringify(data),retain});
const snapshot=()=>run(safetyRead,{}).payload;
publish('safety',packet,true);
assert.equal(snapshot().esp,null);
publish('safety',packet);
assert.equal(snapshot().esp.reply,packet.reply);
publish('safety',{...packet,at:packet.at-60});
assert.equal(snapshot().esp,null);
publish('safety',{...packet,armed:undefined});
assert.equal(snapshot().esp,null);
publish('safety',packet);
publish('event',{event:'TELINOX_LOST',uptime_ms:100});
assert.equal(snapshot().esp,null);
publish('event',{event:'CLOSE_REQUESTED',uptime_ms:101});
publish('event',{event:'CLOSE_COMPLETE',uptime_ms:30101});
assert.equal(snapshot().events.at(-1).duration,30000);
for(let i=0;i<80;i++) publish('event',{event:'STOPPED',uptime_ms:i});
assert.equal(snapshot().events.length,64);

const originalNow=Date.now;
try {
  Date.now=()=>packet.at*1000+129;
  publish('safety',{...packet,at:packet.at+1});
  assert.equal(snapshot().esp.at,packet.at);
  assert.equal(snapshot().esp.rain,packet.rain-1);
  assert.equal(snapshot().esp.reply,packet.reply-1);
  publish('safety',{...packet,at:packet.at+2});
  assert.equal(snapshot().esp,null);
  store.delete('solo_v2');
  run(solo,{statusCode:200,payload:{LastReadings:{dataGMTTime:ts,rain:4608,rainSafe:'Safe',hum:-1,dewp:100,temp:13}}});
  assert(read('humidity').ErrorNumber && read('dewpoint').ErrorNumber);
  assert.equal(read('rainrate').Value,0);
} finally {Date.now=originalNow}
for (const fault of ['TIMEOUT_OPEN','TIMEOUT_CLOSE','LIMITS_UNKNOWN','CLOSE_RECOVERY_EXHAUSTED','BOTH_LIMITS']) {
  publish('event',{event:'FAULT_LATCHED',fault,uptime_ms:1000+snapshot().events.at(-1).uptime});
  assert.equal(snapshot().events.at(-1).code,fault);
}
publish('event',{event:'FAULT_LATCHED',fault:'unexpected',uptime_ms:9001});
assert.equal(snapshot().events.at(-1).code,undefined);
for (const event of ['FAULT_CLEAR_REJECTED','FAULT_CLEARED_MANUALLY']) {
  publish('event',{event,uptime_ms:9002});
  assert.equal(snapshot().events.at(-1).name,event);
}
