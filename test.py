#!/usr/bin/python3
"""Safety tests with a simulated fan (--dry-run). Needs no sudo and never changes the real fan."""
import os, shutil, signal, socket, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
here = os.path.dirname(os.path.abspath(__file__))
HELPER, APP = here + '/build/macminifan-helper', here + '/build/Mac Mini Fan.app/Contents/MacOS/MacMiniFan'
tmp = tempfile.mkdtemp(prefix='fan', dir='/tmp')

class Rig:
    def __init__(s, name, temps='60 70', uid=None, timeout='5', fans='1'):
        s.sock, s.file = f'{tmp}/{name}.s', f'{tmp}/{name}.t'
        s.temps(temps)
        s.p = subprocess.Popen([HELPER, '--dry-run', '--uid', str(uid or os.getuid()), '--socket', s.sock,
                                '--fake', s.file, '--timeout', timeout, '--fake-fans', fans], stderr=subprocess.PIPE, text=True)
        for _ in range(50):
            if os.path.exists(s.sock): break
            time.sleep(.1)
        time.sleep(.5)
    def temps(s, t):
        with open(s.file + 'x', 'w') as f: f.write(t)
        os.replace(s.file + 'x', s.file)
    def ask(s, c):
        k = socket.socket(socket.AF_UNIX); k.settimeout(3); k.connect(s.sock)
        try: k.sendall(c.encode() + b'\n'); r = k.recv(512).decode().strip()
        finally: k.close()
        return dict(x.split('=', 1) for x in r.split()[1:]) if r.startswith('ok') else r
    def hold(s, c, secs):
        end = time.time() + secs
        while time.time() < end: r = s.ask(c); time.sleep(.5)
        return r
    def stop(s): s.p.send_signal(signal.SIGTERM); return s.p.communicate(timeout=5)[1], s.p.returncode

def need(c, why): 
    if not c: raise AssertionError(why)

def bad_commands():
    r = Rig('bad')
    for c in ['', 'fixed', 'fixed nan', 'fixed inf', 'fixed 0', 'fixed 99999', 'fixed -1', 'fixed 3000 x', 'curve 80', 'curve 90 60',
              'curve 75 76', 'curve 10 80', 'curve 75 200', 'curve nan 80', 'write F0Tg 1', 'x' * 60]:
        a = r.ask(c); need(isinstance(a, str) and a.startswith('error'), f'{c!r} -> {a}')
    need(r.ask('status')['mode'] == 'auto', 'mode changed'); r.stop()
def fixed_and_exit():
    r = Rig('fixed'); a = r.ask('fixed 3000'); a = r.hold('fixed 3000', 3)
    need(a['mode'] == 'fixed' and a['manual'] == '1' and a['target'] == '3000', a)
    a = r.ask('auto'); need(a['mode'] == 'auto', a); time.sleep(2.5); need(r.ask('status')['manual'] == '0', 'still manual')
    r.ask('fixed 3000'); log, code = r.stop(); need(code == 0 and 'fan is on auto' in log, log)
def heartbeat():
    r = Rig('beat'); r.ask('fixed 3000')
    end = time.time() + 9
    while time.time() < end: a = r.ask('status'); time.sleep(.5)     # status alone must not keep it alive
    need(a['mode'] == 'auto' and a['manual'] == '0', a); r.stop()
def curve():
    r = Rig('curve', '60 70'); a = r.hold('curve 75 90', 3); need(a['target'] == a['min'], a)
    r.temps('82.5 90'); a = r.hold('curve 75 90', 22); need(2900 <= float(a['target']) <= 3150, a)
    r.temps('60 70'); b = r.hold('curve 75 90', 4.5); need(float(a['target']) - float(b['target']) <= 460, ('dropped too fast', a, b)); r.stop()
def overheat():
    r = Rig('hot', '85 101'); a = r.hold('fixed 2000', 6); need(a['overheat'] == '1' and a['target'] == a['max'], a)
    r.temps('70 80'); a = r.hold('fixed 2000', 5); need(a['overheat'] == '0' and a['target'] == '2000', a); r.stop()
def one_spike():
    r = Rig('spike', '70 80'); r.hold('fixed 2000', 2); r.temps('80 101'); time.sleep(1.2); r.temps('70 80')
    a = r.hold('fixed 2000', 3); need(a['target'] == '2000', a); r.stop()
def sensor_failure():
    r = Rig('sens'); r.ask('fixed 3000'); r.temps('fail'); a = r.hold('fixed 3000', 5)
    need(a['mode'] == 'auto' and a['manual'] == '0' and a['err'] == 'sensor-failure', a); r.stop()
def write_rejected():
    r = Rig('wr', '60 70 writefail'); r.ask('fixed 3000'); a = r.hold('fixed 3000', 3); need(a['mode'] == 'auto' and a['err'] == 'write-rejected', a); r.stop()
def taken_back():
    r = Rig('rev', '60 70 revert'); r.ask('fixed 3000'); a = r.hold('fixed 3000', 10)
    need(a['mode'] == 'auto' and a['err'] == 'control-taken-back', a); r.stop()
def target_overwritten():
    r = Rig('stomp', '60 70 stomp'); r.ask('fixed 3000'); a = r.hold('fixed 3000', 10)
    need(a['mode'] == 'auto' and a['err'] == 'control-taken-back', a); r.stop()
def two_fans():
    r = Rig('two', fans='2'); a = r.hold('fixed 3000', 3)
    need(a['target'] == '3000' and a['target2'] == '3000' and a['manual'] == '1', a)
    a = r.ask('auto'); time.sleep(2.5); a = r.ask('status'); need(a['manual'] == '0' and a['target2'] == '1700', a); r.stop()
def second_fan_overwritten():
    r = Rig('stomp2', '60 70 stomp2', fans='2'); r.ask('fixed 3000'); a = r.hold('fixed 3000', 10)
    need(a['mode'] == 'auto' and a['err'] == 'control-taken-back', a); r.stop()
def sleep_wake():
    r = Rig('sleep'); r.hold('fixed 3000', 2); r.p.send_signal(signal.SIGUSR1); time.sleep(.3)
    a = r.hold('fixed 3000', 5); need(a['mode'] == 'auto' and a['manual'] == '0', ('took the fan back while sleeping', a))
    r.p.send_signal(signal.SIGUSR2); time.sleep(.3); a = r.hold('fixed 3000', 3)
    need(a['mode'] == 'fixed' and a['manual'] == '1', ('not restored after wake', a)); r.stop()
def error_then_auto():
    r = Rig('recover'); r.ask('fixed 3000'); r.temps('fail'); r.hold('fixed 3000', 3); r.temps('60 70'); time.sleep(2.2)
    a = r.ask('fixed 3000'); need(a['mode'] == 'auto', ('retried during the 30 s wait', a))
    a = r.ask('auto'); need(a['err'] == 'none', a)
    a = r.ask('fixed 3000'); need(a['mode'] == 'fixed', ('choosing Automatic should clear the wait', a)); r.stop()
def silent_client():
    r = Rig('silent'); k = socket.socket(socket.AF_UNIX); k.connect(r.sock)     # connects, sends nothing
    t = time.time(); a = r.ask('status'); k.close()
    need(a['mode'] == 'auto' and time.time() - t < 2, 'one silent client blocked the helper'); r.stop()
def restart():
    r = Rig('restart'); r.ask('fixed 3000'); r.p.kill(); r.p.wait()             # crash: leaves its socket behind
    n = Rig('restart'); a = n.ask('status'); need(a['mode'] == 'auto' and a['manual'] == '0', a); n.stop()
    need(not os.path.exists(n.sock), 'socket left behind after a clean stop')
def scripts_need_sudo():
    for s in ('install.sh', 'uninstall.sh'):
        p = subprocess.run([f'{here}/{s}'], capture_output=True, text=True)
        need(p.returncode == 1 and 'sudo' in p.stdout, (s, p.stdout, p.stderr))
def other_user():
    r = Rig('uid', uid=os.getuid())
    need(oct(os.stat(r.sock).st_mode & 0o777) == '0o600', 'socket is open to others'); r.stop()
    need(subprocess.run([HELPER, '--uid', '501'], capture_output=True).returncode == 1, 'ran for real without root')
    need(subprocess.run([HELPER, '--socket', '/tmp/x', '--uid', '501'], capture_output=True).returncode == 2, 'test option allowed for real')
def app_link():
    r = Rig('app'); env = dict(os.environ, MACMINIFAN_SOCKET=r.sock)
    a = subprocess.Popen([APP, '-rule', 'YES', '-start', '70', '-full', '90'], env=env)   # arguments are not saved
    try:
        time.sleep(7); s = r.ask('status'); need(a.poll() is None, 'app exited'); need(s['mode'] == 'curve', s)
    finally: a.kill(); a.wait()
    time.sleep(8); s = r.ask('status'); need(s['mode'] == 'auto', ('app killed but fan still manual', s)); r.stop()

tests = [bad_commands, fixed_and_exit, heartbeat, curve, overheat, one_spike, sensor_failure, write_rejected, taken_back, target_overwritten, two_fans, second_fan_overwritten, sleep_wake, error_then_auto, silent_client, restart,
         scripts_need_sudo, other_user, app_link]
def run(t):
    try: t(); return t.__name__, None
    except Exception as e: return t.__name__, repr(e)
if os.getuid() == 0: sys.exit("Run the tests without sudo")
with ThreadPoolExecutor(len(tests)) as ex: res = list(ex.map(run, tests))
for n, e in res: print('PASS' if not e else 'FAIL', n, e or '')
subprocess.run(['pkill', '-f', tmp]); shutil.rmtree(tmp, ignore_errors=True); sys.exit(any(e for _, e in res))
