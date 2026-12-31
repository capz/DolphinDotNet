import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'scripts'))
spec=importlib.util.spec_from_file_location('bba',ROOT/'scripts/build_bba_overlay.py');bba=importlib.util.module_from_spec(spec);spec.loader.exec_module(bba)
class WindowBounds(unittest.TestCase):
 def test_reject_overflow_and_small_window_before_source_access(self):
  for window in (0,2919,65536,1000000):
   with self.assertRaises(ValueError):bba.prepare(Path('/does-not-exist'),Path('/unused'),window)
 def test_receive_ring_and_recovery(self):
  with tempfile.TemporaryDirectory() as temporary:
   binary=Path(temporary)/'bba_receive_host'
   subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror',
                   str(ROOT/'tests/bba_receive_host.c'),'-o',str(binary)],check=True)
   subprocess.run([str(binary)],check=True)
if __name__=='__main__':unittest.main()
