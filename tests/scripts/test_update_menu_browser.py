"""Exercise local-file selection gates without serial hardware or uploads."""
import functools
import subprocess
import tempfile
import threading
import unittest
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


class UpdateMenuBrowserTests(unittest.TestCase):
    def test_menu_and_selection_states(self):
        web = Path(__file__).parents[2] / 'scripts/luna/web'
        harness = '''<body><script type="module">
        try {
          const doc=new DOMParser().parseFromString(await (await fetch('/monitor.html')).text(),'text/html');
          const system=doc.getElementById('system'),panel=doc.getElementById('firmware-update');
          if(system.lastElementChild!==panel||panel.tagName!=='DETAILS'||panel.open)throw Error('menu placement');
          document.body.append(document.importNode(panel,true));
          const {ready,tr,locale,message,translate}=await import('/i18n.js');await ready;
          const {mountUpdate}=await import('/firmware-update.js');
          const {isExpert,setExpert}=await import('/expert-mode.js');
          document.body.append(document.importNode(doc.querySelector('style'),true),document.importNode(doc.querySelector('header'),true));
          translate(document);
          const code=doc.querySelector('script[type="module"]').textContent;
          const headerCode=code.slice(code.indexOf('function header(snapshot)'),code.indexOf('async function refresh()'));
          const header=new Function('$','tr','isExpert','locale','message',headerCode+';return header;')(id=>document.getElementById(id),tr,isExpert,locale,message);
          const online={connection:{state:'online'},data:{identity:{application:'Test Board'}},records:{}};
          setExpert(true);header(online);
          const suffix=document.getElementById('expert-title');
          if(suffix.hidden||suffix.querySelector('em').textContent!==tr('expert_mode'))throw Error('expert title missing');
          if(getComputedStyle(suffix.querySelector('em')).fontStyle!=='italic')throw Error('expert title not italic');
          header(online);if(document.getElementById('board-title').textContent!=='Test Board')throw Error('title damaged by refresh');
          setExpert(false);header(online);if(!suffix.hidden)throw Error('expert title remains');
          setExpert(true);header(null);if(!suffix.hidden||document.getElementById('board-title').textContent!==tr('offline'))throw Error('offline title');
          setExpert(false);
          if(isExpert()||document.getElementById('update-expert'))throw Error('independent expert mode remains');
          let state='disabled',next;
          window.fetch=async()=>({ok:true,json:async()=>({state})});
          window.setTimeout=callback=>{next=callback;};
          const tick=async()=>{for(let i=0;i<12;i++)await Promise.resolve();};
          mountUpdate();await tick();
          setExpert(true);
          if(document.getElementById('update-expert-note').hidden)throw Error('expert note missing');
          setExpert(false);
          if(!document.getElementById('update-expert-note').hidden)throw Error('expert note remains');
          const file=document.getElementById('update-file'),preview=document.getElementById('update-preview');
          if(file.disabled||!preview.disabled||document.getElementById('update-setup').hidden)throw Error('disabled port gate');
          const transfer=new DataTransfer();transfer.items.add(new File([new Uint8Array(64)],'firmware.bin'));file.files=transfer.files;
          state='idle';next();await tick();
          if(file.disabled||preview.disabled)throw Error('idle gate');
          for(state of ['inspect','starting','shutdown','upload','verify','restart']){
            next();await tick();if(!file.disabled||!preview.disabled)throw Error('busy gate '+state);
          }
          state='error';next();await tick();if(file.disabled||preview.disabled)throw Error('retry gate');
          document.body.dataset.result='PASS';
        }catch(e){document.body.dataset.result='FAIL '+e.message;}
        </script>'''

        class Handler(SimpleHTTPRequestHandler):
            def do_GET(self):
                if self.path == '/test':
                    self.send_response(200)
                    self.send_header('Content-Type', 'text/html')
                    self.end_headers()
                    self.wfile.write(harness.encode())
                else:
                    super().do_GET()
            def log_message(self, *_args):
                pass

        server = ThreadingHTTPServer(('127.0.0.1', 0), functools.partial(Handler, directory=str(web)))
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            with tempfile.TemporaryDirectory(prefix='luna-update-menu-') as profile:
                result = subprocess.run(['/opt/google/chrome/chrome', '--headless', '--no-sandbox',
                    '--disable-gpu', '--disable-background-networking', '--no-first-run',
                    '--dump-dom', '--virtual-time-budget=10000', f'--user-data-dir={profile}',
                    f'http://127.0.0.1:{server.server_port}/test'], capture_output=True, text=True, timeout=30)
                self.assertIn('data-result="PASS"', result.stdout, result.stdout+result.stderr)
        finally:
            server.shutdown()
            thread.join()
            server.server_close()
