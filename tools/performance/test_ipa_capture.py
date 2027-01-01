"""Host-only fixtures. No device, source APK, or real logs required."""
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import zipfile
import ipa_capture as c

def ring():
    data=bytearray(8192+sum(c.SLOTS)*64)
    struct.pack_into('<5q',data,0,c.MAGIC,123,100,200,100)
    def event(p,n,kind,t,src,a,b,z):
        off=8192+(sum(c.SLOTS[:p])+(n-1)%c.SLOTS[p])*64
        struct.pack_into('<8q',data,off,n,t,t,kind,src,a,b,z)
        struct.pack_into('<q',data,64+p*8,n)
    event(1,1,20,1,0,0,11000000000,0)
    event(1,2,97,2,100,14,2,8)
    event(1,3,97,3,100,14,7,11)
    event(1,4,20,4,0,0,18000000000,0)
    event(0,4097,12,3,0,1,1,0)
    event(6,1,41,2,0,0,0,0)
    struct.pack_into('<q',data,64+6*8,c.SLOTS[6]+3)
    return data

class Job:
    def __init__(self,*cmd,**kw):
        self.stdin=io.BytesIO()
    def wait(self,timeout=None):
        self.rc=0
        return 0
    def poll(self): return getattr(self,'rc',None)

class Test(unittest.TestCase):
    def setUp(self):
        self.dir=tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.path=Path(self.dir.name)
        self.data=ring()
        self.commands=[]
        self.seconds=iter([b'10',b'11',b'12',b'20'])
        self.version=b'versionName=0.3.30 versionCode=103342'
        self.enabled='true'
        self.stale=False
        self.missing=False
        self.seq=5
    def adb(self,cmd,timeout=20):
        self.commands.append(cmd)
        if 'get-state' in cmd:return b'device'
        if 'get-serialno' in cmd:return b'fixture'
        if 'dumpsys' in cmd:return self.version
        if 'getprop' in cmd:return b'fixture'
        if 'shared_prefs/performance_capture.xml' in cmd:
            return ('<map><boolean name="enabled" value="'+self.enabled+'"/><long name="active" value="123"/></map>').encode()
        if 'head' in cmd:
            if '80' in cmd:
                self.seq+=int(not self.stale)
                return bytes(72)+struct.pack('<q',self.seq)
            return self.data[:40]
        if '/proc/uptime' in cmd:return next(self.seconds)
        if 'pull' in cmd:
            if self.missing: raise RuntimeError('absent')
            Path(cmd[-1]).write_bytes(b'x'*1024)
        if 'cat' in cmd:return self.data
        if 'id' in cmd:return b'10001'
        return b'ok'
    def go(self,*argv):
        with patch.object(c,'run',self.adb),patch.object(c.subprocess,'Popen',Job), \
             patch('builtins.input',return_value=''),patch.object(c.time,'sleep'), \
             patch('sys.argv',['capture','--output',self.dir.name,*argv]):
            result=c.main()
        self.assertFalse(any('uninstall' in x or 'install' in x or 'clear' in x for x in self.commands))
        return result
    def test_video(self):
        self.assertEqual(self.go('--video'),0)
        with zipfile.ZipFile(next(self.path.glob('*.zip'))) as z:
            self.assertIn('screen.mp4',z.namelist())
            self.assertIn('system.perfetto-trace',z.namelist())
            rec=json.loads(z.read('session.json'))['recorder']
            self.assertEqual(rec['observed_audio_deltas'][0]['reprimes'],5)
            self.assertEqual(rec['observed_audio_deltas'][0]['underruns'],3)
            self.assertEqual(rec['partitions'][0]['overwritten'],1)
            self.assertEqual(rec['partitions'][6]['overwritten'],0)
            self.assertIn(b'[1,2,97,2,2,100,14,2,8]',z.read('performance-current.jsonl'))
    def test_snapshot(self):
        self.assertEqual(self.go('--snapshot'),0)
        with zipfile.ZipFile(next(self.path.glob('*.zip'))) as z:
            self.assertNotIn('screen.mp4',z.namelist())
            self.assertNotIn('system.perfetto-trace',z.namelist())
            self.assertIn('performance-current.jsonl',z.namelist())
    def test_mismatch(self):
        self.version=b'versionName=0.3.29 versionCode=103332'
        self.assertEqual(self.go(),1)
    def test_stale(self):
        self.stale=True
        self.assertEqual(self.go(),1)
    def test_off(self):
        self.enabled='false'
        self.assertEqual(self.go('--snapshot'),1)
    def test_missing_trace(self):
        self.missing=True
        self.assertEqual(self.go(),2)
        self.assertTrue(list(self.path.glob('*.zip')))
    def test_truncated(self):
        with self.assertRaises(ValueError):
            c.decode(self.data[:-1],self.path/'x',0,1)
    def test_bad_header(self):
        self.data[0]=0
        with self.assertRaises(ValueError):
            c.decode(self.data,self.path/'x',0,1)
if __name__=='__main__':
    unittest.main()
