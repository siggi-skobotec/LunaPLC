"""Browser language negotiation and L260009 rendering, without UART access."""
import json
import re
import subprocess
import tempfile
import threading
import unittest
from http.server import ThreadingHTTPServer
from pathlib import Path
from scripts.luna.commands.monitor import MonitorBridge, _handler
from test_monitor_web import SerialModule


@unittest.skipUnless(Path('/opt/google/chrome/chrome').exists(), 'Chrome unavailable')
class LanguageBrowserTest(unittest.TestCase):
    def test_language_priority_fallback_and_sensor_view(self):
        web = Path(__file__).parents[2] / 'scripts/luna/web/monitor.html'
        bridge = MonitorBridge(SerialModule, 'SIMULATED', 115200)
        base = _handler(bridge, web)
        preferences = []
        script = """<!doctype html><html><body><div id="root"></div><script>
        Object.defineProperty(navigator,'languages',{value:PREFERENCES});
        window.onerror=event=>document.body.dataset.result='FAIL '+event;
        </script><script type="module">
        try {
          const i18n=await import('/i18n.js'); await i18n.ready;
          const expected=EXPECTED;
          if(document.documentElement.lang!==expected)throw Error('language priority');
          if(i18n.message('target heartbeat timeout')!==(expected==='de'?'Zeitüberschreitung beim Geräte-Heartbeat':'target heartbeat timeout'))throw Error('backend translation');
          if(i18n.message('RAW DEVICE LOG')!=='RAW DEVICE LOG')throw Error('raw log translated');
          const doc=new DOMParser().parseFromString(await (await fetch('/projects/l260009.html')).text(),'text/html');
          const root=document.getElementById('root').attachShadow({mode:'open'});
          root.replaceChildren(...doc.querySelector('main').children);
          const module=await import('/projects/l260009.js');const cleanup=module.mount(root);
          for(let i=0;i<100&&!root.getElementById('sensors').children.length;i++)await new Promise(r=>setTimeout(r,100));
          if(root.getElementById('sensors').children.length!==8)throw Error('sensor rows');
          if(!root.getElementById('sensors').textContent.includes(expected==='de'?'warte auf Status':'waiting for status'))throw Error('dynamic translation');
          if(root.getElementById('dewpoint-save').textContent!==(expected==='de'?'Im EEPROM speichern':'Save to EEPROM'))throw Error('static translation');
          cleanup();document.body.dataset.result='PASS';
        }catch(e){document.body.dataset.result='FAIL '+e.message;}
        </script></body></html>"""

        class Handler(base):
            def do_GET(self):
                if self.path == '/test':
                    page = script.replace('PREFERENCES', json.dumps(preferences)).replace('EXPECTED', json.dumps(expected))
                    self._bytes(200, page.encode(), 'text/html; charset=utf-8')
                else:
                    super().do_GET()

        server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            for preferences, expected in ((['fr-CA', 'de-AT', 'en'], 'de'),
                                          (['en-GB', 'de'], 'en'), (['es-ES'], 'en')):
                with self.subTest(preferences=preferences), tempfile.TemporaryDirectory(prefix='luna-i18n-') as profile:
                    result = subprocess.run(['/opt/google/chrome/chrome', '--headless', '--no-sandbox',
                        '--disable-gpu', '--disable-background-networking', '--no-first-run',
                        '--no-default-browser-check', '--dump-dom', '--virtual-time-budget=15000',
                        f'--user-data-dir={profile}', f'http://127.0.0.1:{server.server_port}/test'],
                        capture_output=True, text=True, timeout=30)
                    outcome = re.search(r'data-result="([^"]*)"', result.stdout)
                    self.assertIsNotNone(outcome, result.stderr[-1000:])
                    self.assertEqual(outcome.group(1), 'PASS')
        finally:
            server.shutdown()
            server.server_close()
            thread.join()
