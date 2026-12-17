#!/usr/bin/python3
"""Run with --check as dom, or as root with --install to activate."""
import os, sys, time, shutil, subprocess, tempfile
from pathlib import Path

sys.path.insert(0, '/usr/share/weewx')
sys.dont_write_bytecode = True
from configobj import ConfigObj
from user import mqtt
import weewx

module = Path('/usr/share/weewx/user/roof_live.py')
cfg = Path('/etc/weewx/weewx.conf')
service = 'user.roof_live.RoofLive'
plugin = """
from copy import deepcopy
from user.mqtt import MQTT

class RoofLive(MQTT):
    def __init__(self, engine, config_dict):
        local = deepcopy(config_dict)
        options = local['StdRESTful']['MQTT']
        options.update(dict(topic='roofweather', binding='loop', retain='false',
                            aggregation='aggregate', augment_record='false',
                            max_backlog=2, stale=15, max_tries=1, log_success=False))
        super(RoofLive, self).__init__(engine, local)
"""
def run():
    if sys.argv[1:] not in (['--check'], ['--install']):
        sys.exit('Specify --check or --install')
    original = cfg.read_text()
    if module.exists() or module.is_symlink() or service in original:
        sys.exit('Existing roof_live installation found. No changes made.')
    needle = 'user.mqtt.MQTT\n'
    if original.count(needle)!=1:
        sys.exit('Unexpected MQTT service configuration')
    edited = original.replace(needle,'user.mqtt.MQTT, '+service+'\n')
    config = ConfigObj(edited.splitlines(),interpolation=False)
    assert service in config['Engine']['Services']['restful_services']
    # Exercise the installed extension without starting a network thread.
    ns = {}
    exec(compile(plugin,str(module),'exec'),ns)
    bound = []
    class Engine:
        def bind(self,event,callback): bound.append(event)
    mqtt.MQTTThread.start = lambda self: None
    instance = ns['RoofLive'](Engine(),config)
    thread = instance.archive_thread
    assert bound == [weewx.NEW_LOOP_PACKET] and thread.topic=='roofweather' and not thread.retain
    assert config['StdRESTful']['MQTT']['topic']=='weather'
    sample = thread.filter_data(dict(dateTime=1700000000,usUnits=weewx.METRIC,
        windSpeed=18,windDir=90,windGust=22,outTemp=10,pressure=990))
    print('Test packet fields:', sorted(sample))
    assert {'dateTime','windSpeed_kph','windGust_kph','windDir','outTemp_C','pressure_mbar'} <= set(sample)
    if sys.argv[1]=='--check':
        print('Preflight passed. No changes made.')
        return
    if os.geteuid()!=0 or not __debug__:
        sys.exit('Run as root with python3 and checks enabled')
    backup = Path(tempfile.mkdtemp(prefix='roof-weather-',dir='/root'))/'weewx.conf'
    shutil.copy2(cfg,backup)
    print('Original:',backup,flush=True)
    if original!=cfg.read_text(): sys.exit('Configuration changed')
    with module.open('x') as output: output.write(plugin)
    module.chmod(0o644)
    try:
        with tempfile.NamedTemporaryFile(dir=str(cfg.parent),delete=False) as tmp:
            tmp.write(edited.encode())
        shutil.copymode(cfg,tmp.name)
        os.replace(tmp.name,cfg)
        subprocess.run(['systemctl','restart','weewx'],check=True)
        time.sleep(12)
        subprocess.run(['systemctl','is-active','--quiet','weewx'],check=True)
        os.kill(int(Path('/var/run/weewx.pid').read_text().strip()),0)
    except BaseException:
        shutil.copy2(backup,cfg)
        module.unlink()
        subprocess.run(['systemctl','restart','weewx'],check=True)
        raise
    print('Started roofweather/loop. Verify sample ages on data.')
if __name__=='__main__': run()
