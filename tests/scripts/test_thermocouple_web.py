"""Real browser smoke test against a simulated thermocouple, never a UART."""
import struct
import re
import subprocess
import tempfile
import threading
import time
import unittest
from http import HTTPStatus
from http.server import ThreadingHTTPServer
from pathlib import Path
from scripts.luna.commands.monitor import MonitorBridge, _handler
from scripts.luna.monitor_protocol import Parser
from scripts.luna.monitor_projects.l260007 import APPLICATION_ID
import test_thermocouple as fixtures


class ThermocoupleBrowserTest(unittest.TestCase):
    @unittest.skipUnless(Path('/opt/google/chrome/chrome').exists(), 'Chrome unavailable')
    def test_lab_zero_and_confirmed_curve_in_browser(self):
        self.run_browser('de-DE')

    @unittest.skipUnless(Path('/opt/google/chrome/chrome').exists(), 'Chrome unavailable')
    def test_english_lab_zero_and_curve(self):
        self.run_browser('en-GB', '3840,2160')

    @unittest.skipUnless(Path('/opt/google/chrome/chrome').exists(), 'Chrome unavailable')
    def test_scaled_4k_layout(self):
        self.run_browser('de-DE', '1920,1080')

    def run_browser(self, language, window='2560,1440'):
        class SerialModule:
            SerialException = OSError
        bridge = MonitorBridge(SerialModule, 'SIMULATED', 115200)
        bridge.application_id = APPLICATION_ID
        bridge.compatible = True
        bridge.target_session = 1
        bridge.state['connection'] = {'state':'online','reason':'simulation'}
        bridge.state['manifest'] = [{'id':128,'capabilities':0x47}]
        bridge.thermocouple = fixtures.ThermocoupleTests().populated()
        initial_live = dict(bridge.thermocouple.live)
        bridge.thermocouple.accept(6, struct.pack('<IIIIf', 180, 0, 0, 0, 320))
        bridge.thermocouple.accept(7, struct.pack('<IIIIIf', 0, 0, 0, 10, 0, float('nan')))
        bridge.thermocouple.accept(8, struct.pack('<fIIII', 0, 0, 0, 0, 0))
        bridge.thermocouple.live = initial_live
        for second in range(1,11):
            del bridge.thermocouple.live[second]
        bridge.thermocouple.accept(3,fixtures.wire(fixtures.record(10,[(320,25)]*10)))
        web = Path(__file__).parents[2] / 'scripts/luna/web/monitor.html'
        base = _handler(bridge,web)
        # Exercise the real module and handlers; assertions surface in the DOM
        # so no Selenium/Playwright/npm dependency is needed.
        script = """<script>
        Object.defineProperty(navigator, 'languages', {value:['de-DE']});
        let simulateOffline=false, cpuPercent=12;
        const originalFetch=window.fetch;
        window.fetch=async (...args)=>{
          const response=await originalFetch(...args);
          if(args[0]!=='/api/v1/diagnostics')return response;
          const snapshot=await response.json();
          snapshot.data.identity={application:'L260007_V40'};
          snapshot.data.mcu={serial_number:'TEST-0123456789'};
          snapshot.data.heartbeat={application_id:0x26000740,flags:6,cpu_average_percent:cpuPercent,ram_total:100,ram_free:88,uptime_ms:1000};
          snapshot.records.heartbeat={stale:false};
          if(simulateOffline)snapshot.connection.state='stale';
          return new Response(JSON.stringify(snapshot),{status:response.status,headers:response.headers});
        };
        const strokeOpacities=[];
        const strokeColors=[];
        const boardStrokes=[];
        const chartLabels=[];
        const originalFillText=CanvasRenderingContext2D.prototype.fillText;
        CanvasRenderingContext2D.prototype.fillText=function(text,...args){chartLabels.push(text);return originalFillText.call(this,text,...args);};
        const originalStroke=CanvasRenderingContext2D.prototype.stroke;
        CanvasRenderingContext2D.prototype.stroke=function(...args){strokeOpacities.push(this.globalAlpha);strokeColors.push(this.strokeStyle);if(this.strokeStyle==='#ff6868')boardStrokes.push({width:this.lineWidth,dash:this.getLineDash(),alpha:this.globalAlpha});return originalStroke.apply(this,args);};
        (async()=>{
          const wait=async f=>{for(let i=0;i<300;i++){if(f())return;await new Promise(r=>setTimeout(r,100));}throw Error('timeout: '+f.toString());};
          try{
            await wait(()=>document.getElementById('project').shadowRoot?.getElementById('write-zero'));
            const root=document.getElementById('project').shadowRoot,$=id=>root.getElementById(id);
            const expertToggle=document.getElementById('expert-toggle');
            const expertPanels=[...root.querySelectorAll('[data-expert-only]')];
            if(expertPanels.length!==2||expertPanels.some(p=>!p.hidden)||!$('cal-toggle').disabled)throw Error('expert default off');
            if(!expertToggle.closest('footer'))throw Error('expert footer control');
            expertToggle.click();
            if(expertPanels.some(p=>p.hidden)||!document.querySelector('header').classList.contains('expert-mode'))throw Error('expert enable');
            expertToggle.click();
            if(expertPanels.some(p=>!p.hidden)||document.querySelector('header').classList.contains('expert-mode')||!$('offset-save').disabled)throw Error('expert disable');
            expertToggle.click();
            await wait(()=>!$('cal-toggle').disabled);
            const title=document.getElementById('board-title'),metrics=document.getElementById('header-metrics');
            if(title.textContent!=='Kompakter Thermosensor für Abgasanlagen'||title.textContent.includes('TEST-0123456789')||!document.getElementById('header-serial').textContent.includes('TEST-0123456789'))throw Error('header identity');
            const percent=value=>value.toLocaleString('de-DE',{minimumFractionDigits:1,maximumFractionDigits:1})+' %';
            if(document.getElementById('header-cpu').textContent!==percent(12))throw Error('fixed CPU decimal');
            if(metrics.hidden||!document.getElementById('connection').closest('footer'))throw Error('header metrics/footer');
            const cpu=document.getElementById('header-cpu'),ram=document.getElementById('header-ram');
            if(metrics.tagName!=='TABLE'||getComputedStyle(metrics).tableLayout!=='fixed'||
                [cpu,ram].some(cell=>getComputedStyle(cell).textAlign!=='right'))throw Error('fixed metric table');
            const headerHeight=document.querySelector('header').getBoundingClientRect().height;
            document.getElementById('system-button').click();
            if(!document.querySelector('header').classList.contains('expert-mode')||document.getElementById('update-expert-note').hidden)throw Error('global expert state');
            if(document.querySelector('header').getBoundingClientRect().height!==headerHeight)throw Error('header changes between tabs');
            document.querySelector('button[data-id="l260007"]').click();
            const background=await fetch('/luna_background.png');
            if(!background.ok||!background.headers.get('content-type').includes('image/png'))throw Error('background asset unavailable');
            const viewport=document.querySelector('.viewport'),wallpaper=document.querySelector('.wallpaper');
            if(getComputedStyle(wallpaper).position!=='fixed'||getComputedStyle(viewport).maskImage==='none')throw Error('fixed background/fade missing');
            if(!getComputedStyle(root.querySelector('.panel')).backgroundColor.includes('0.85'))throw Error('panel alpha missing');
            const wallTop=wallpaper.getBoundingClientRect().top;
            viewport.scrollTop=150;
            if(Math.abs(viewport.scrollTop-Math.min(150,viewport.scrollHeight-viewport.clientHeight))>1||wallpaper.getBoundingClientRect().top!==wallTop)throw Error('scroll/background movement');
            viewport.scrollTop=0;
            if($('reference')||$('preview')||$('save'))throw Error('old calibration still present');
            if(!$('write-zero').disabled)throw Error('write enabled with CAL off');
            if($('measurements').getBoundingClientRect().bottom>innerHeight||$('diagram').getBoundingClientRect().bottom>innerHeight)throw Error('overview does not fit 16:9 viewport '+JSON.stringify({height:innerHeight,table:$('measurements').getBoundingClientRect().toJSON(),chart:$('diagram').getBoundingClientRect().toJSON(),grid:getComputedStyle(root.querySelector('.overview')).gridTemplateColumns}));
            if($('diagram').getBoundingClientRect().top<$('measurements').getBoundingClientRect().bottom)throw Error('default overview must be stacked');
            if(getComputedStyle(root.querySelector('td:nth-child(3)')).display==='none')throw Error('explanation column missing');
            if(!$('noise').closest('td').classList.contains('note')||$('delta-temp').parentElement.contains($('noise')))throw Error('noise must be in comment column');
            if(!$('noise').closest('td').querySelector('[data-i18n="temperature_difference_from_the_connector_calculated_from_u_thermo"]'))throw Error('delta explanation must remain alongside noise');
            if(!/^[0-9.,]+[.,][0-9]{4} K$/.test($('noise').textContent)||!$('noise').parentElement.textContent.endsWith('*'))throw Error('four-decimal noise/footnote');
            if(!$('drift').closest('table'))throw Error('drift row missing');
            $('compact-view').click();
            if($('diagram').getBoundingClientRect().left<=$('measurements').getBoundingClientRect().left)throw Error('compact overview must be side by side');
            $('compact-view').click();
            if($('statistics').getBoundingClientRect().top<=$('write-zero').getBoundingClientRect().top)throw Error('statistics must be below calibration');
            if(!$('raw-voltage').closest('table'))throw Error('measurement table missing');
            if(!chartLabels.some(t=>/^-?[0-9.]+,[0-9]{2}$/.test(t)))throw Error('two-decimal chart labels missing');
            if($('raw-voltage').textContent!=='320,00 mV'||$('zero-voltage').textContent!=='274,00 mV'||$('thermo-voltage').textContent!=='1.533 µV')throw Error('voltage formatting/conversion');
            const expectedDelta=(46/30)*(19.542-.1652*(46/30));
            if($('delta-temp').textContent!==expectedDelta.toLocaleString('de-DE',{minimumFractionDigits:2,maximumFractionDigits:2})+' K')throw Error('delta conversion');
            if($('board-temp').textContent!=='25,00 °C')throw Error('board temperature');
            if(!$('curve-previous').disabled)throw Error('missing previous curve should be disabled');
            if(!strokeOpacities.some(a=>Math.abs(a-.55)<.001)||!strokeOpacities.includes(1))throw Error('history/live opacity missing');
            if(!$('curve-board').checked||!boardStrokes.some(s=>s.width===1&&s.dash.join(',')==='1,4'))throw Error('thin dotted board curve missing');
            if(!boardStrokes.some(s=>Math.abs(s.alpha-.55)<.001)||!boardStrokes.some(s=>s.alpha===1))throw Error('board history/live opacity');
            strokeColors.length=0;$('curve-board').click();
            if(strokeColors.includes('#ff6868'))throw Error('unchecked board still drawn');
            $('curve-board').click();
            strokeColors.length=0;$('curve-current').click();
            if(strokeColors.includes('#55aaff'))throw Error('unchecked current still drawn');
            chartLabels.length=0;$('curve-board').dispatchEvent(new Event('change'));
            if(!chartLabels.includes((25).toLocaleString('de-DE',{minimumFractionDigits:2,maximumFractionDigits:2})))throw Error('board curve must use recorded 25 degrees, independent of zero');
            if(!strokeColors.includes('#ff6868'))throw Error('board-only curve missing');
            $('curve-current').click();
            if(!strokeColors.includes('#55aaff'))throw Error('current curve did not return');
            $('cal-toggle').click();
            await wait(()=>$('cal-state').textContent.includes('CAL EIN')&&!$('write-zero').disabled);
            if($('live').textContent!=='—'||$('board-temp').textContent!=='—')throw Error('stale CAL temperature');
            $('write-zero').click();
            await wait(()=>$('cal-message').textContent.includes('zurückgelesen'));
            if(!$('progress').textContent.includes('10 / 10'))throw Error('sample count missing');
            if(!$('calibration').textContent.includes('Kalibrierstand 1'))throw Error('revision missing');
            if($('curve-previous').disabled)throw Error('previous curve unavailable after save');
            $('cal-toggle').click();
            await wait(()=>$('cal-state').textContent.includes('CAL AUS'));
            await wait(()=>!$('offset-save').disabled);
            const rawBefore=$('raw-voltage').textContent,boardBefore=$('board-temp').textContent,zeroBefore=$('zero-voltage').textContent;
            const before=await (await originalFetch('/api/v1/thermocouple')).json();
            $('offset-input').value='-5';$('offset-input').dispatchEvent(new Event('input'));
            $('offset-save').click();
            await wait(()=>$('temperature-offset').textContent===(-5).toLocaleString('de-DE',{minimumFractionDigits:2,maximumFractionDigits:2})+' K'&&!$('offset-save').disabled);
            if($('raw-voltage').textContent!==rawBefore||$('board-temp').textContent!==boardBefore||$('zero-voltage').textContent!==zeroBefore)throw Error('offset changed raw/board/zero');
            const after=await (await originalFetch('/api/v1/thermocouple')).json();
            if(after.data.offset_message!=='offset_saved'||JSON.stringify(before.data.records)!==JSON.stringify(after.data.records))throw Error('offset not confirmed/raw records changed');
            const r=after.data.live_record,d=after.data.settings.zero_mv-274;
            const expected=r.a+r.b*d-.1652/900*d*d-5;
            if($('live').textContent!==expected.toLocaleString('de-DE',{minimumFractionDigits:2,maximumFractionDigits:2})+' °C')throw Error('corrected live value');
            if($('curve-previous').disabled)throw Error('previous interpretation missing');
            simulateOffline=true;
            await wait(()=>title.textContent==='Offline');
            if(!metrics.hidden||title.textContent!=='Offline')throw Error('offline header');
            simulateOffline=false;
            await wait(()=>document.getElementById('header-serial').textContent.includes('TEST-0123456789'));
            if(metrics.hidden)throw Error('header reconnect');
            const columns=()=>Array.from(metrics.tBodies[0].rows[0].cells,cell=>{
              const {left,right}=cell.getBoundingClientRect();return [left,right];
            });
            cpuPercent=99.9;
            await wait(()=>cpu.textContent===percent(99.9));
            const positions=JSON.stringify(columns());
            cpuPercent=100;
            await wait(()=>cpu.textContent===percent(100));
            if(JSON.stringify(columns())!==positions)throw Error('metric columns move at 100 percent');
            document.body.dataset.testResult='PASS';
          }catch(e){document.body.dataset.testResult='FAIL '+e.message+' '+document.getElementById('project').shadowRoot?.textContent;}
        })();</script>"""
        if language.startswith('en'):
            for before, after in {
                "Kompakter Thermosensor für Abgasanlagen": "Compact temperature sensor for exhaust systems",
                "value:['de-DE']": "value:['en-GB']",
                "'320,00 mV'": "'320.00 mV'", "'274,00 mV'": "'274.00 mV'",
                "'1.533 µV'": "'1,533 µV'", "'25,00 °C'": "'25.00 °C'",
                "'de-DE'": "'en-US'", "CAL EIN": "CAL ON", "CAL AUS": "CAL OFF",
                "zurückgelesen": "read back", "Kalibrierstand 1": "Calibration revision 1",
                "/^-?[0-9.]+,[0-9]{2}$/": "/^-?[0-9,]+[.][0-9]{2}$/",
            }.items():
                script = script.replace(before, after)
        class Handler(base):
            def do_GET(self):
                if self.path.split('?')[0] == '/':
                    self._bytes(HTTPStatus.OK, (web.read_text()+script).encode(), 'text/html')
                else: super().do_GET()
        server = ThreadingHTTPServer(('127.0.0.1',0),Handler)
        server.daemon_threads = True
        stop = threading.Event()
        class Port:
            def write(self,data):
                for frame in Parser().feed(data):
                    if frame.process == 128 and frame.sub_id == 0x11:
                        request, enabled = struct.unpack('<IB', frame.payload)
                        with bridge.lock:
                            bridge.thermocouple.accept(6, struct.pack('<IIIIf', 181, enabled, 1, request, 257 if enabled else 320))
                            bridge.thermocouple.accept(7, struct.pack('<IIIIIf', 0, 0, 0, 10, enabled, float('nan')))
                            if not enabled:
                                bridge.thermocouple.accept(1, fixtures.wire(fixtures.record(190,[(320,25)])))
                    if frame.process == 128 and frame.sub_id == 0x13:
                        revision, request, offset = struct.unpack('<IIf', frame.payload)
                        with bridge.lock:
                            bridge.thermocouple.accept(8,struct.pack('<fIIII',offset,revision+1,1,request,bridge.host_session))
                    if frame.process == 128 and frame.sub_id == 0x12:
                        rev,cal,request=struct.unpack('<III',frame.payload)
                        with bridge.lock:
                            bridge.thermocouple.accept(7,struct.pack('<IIIIIf',request,1,0,10,0,float('nan')))
        def actor():
            while not stop.is_set():
                with bridge.lock:
                    bridge.last_heartbeat=time.monotonic()
                    bridge.thermocouple.received=bridge.thermocouple.settings_received=time.monotonic()
                    bridge.thermocouple.cal_received=bridge.thermocouple.lab_received=time.monotonic()
                    bridge.thermocouple.offset_received=time.monotonic()
                    lab=bridge.thermocouple.lab
                    if lab and lab['result']==1:
                        count=lab['count']+1
                        bridge.thermocouple.accept(7,struct.pack('<IIIIIf',lab['request'],2 if count==10 else 1,count,10,count==10,257))
                        if count==10:
                            bridge.thermocouple.accept(5,struct.pack('<fIIII',257,1,1,lab['request'],190))
                bridge._drain_commands(Port())
                stop.wait(.02)
        threads=[threading.Thread(target=server.serve_forever),threading.Thread(target=actor)]
        for t in threads:t.start()
        try:
            with tempfile.TemporaryDirectory(prefix='luna-thermo-browser-') as profile:
                result=subprocess.run(['/opt/google/chrome/chrome','--headless','--no-sandbox',
                    '--disable-gpu','--disable-background-networking','--no-first-run',
                    '--no-default-browser-check',f'--user-data-dir={profile}',
                    f'--window-size={window}','--dump-dom','--virtual-time-budget=45000',
                    f'http://127.0.0.1:{server.server_port}/#l260007'],capture_output=True,text=True,timeout=40)
                outcome=re.search(r'data-test-result="([^"]*)"', result.stdout)
                self.assertIsNotNone(outcome, result.stderr[-1000:] + result.stdout[-8000:])
                self.assertEqual(outcome.group(1).split('\n')[0], 'PASS')
            self.assertEqual(bridge.thermocouple.settings['revision'],1)
            self.assertEqual(bridge.thermocouple.previous_zero,257)
            self.assertEqual(bridge.thermocouple.offset['offset_k'],-5)
        finally:
            stop.set();server.shutdown();server.server_close()
            for t in threads:t.join()


if __name__=='__main__':unittest.main()
