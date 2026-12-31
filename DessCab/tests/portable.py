from pathlib import Path
import soundfile as sf
import numpy as np
import sys
import subprocess
from bank_files import NAMES,bank_dir
q,out,app=map(Path,sys.argv[1:])
waves=[]
for name in NAMES:
    ir,sr=sf.read(bank_dir(out)/(name+'.wav'))
    assert sr==48000 and ir.shape==(4096,)
    waves.append(ir*.1020224868894761)
np.array(waves,dtype='<f4').tofile(q/'portable-ir.f32')
(q/'portable-motion.f32').write_bytes((q/'AU-still.f32').read_bytes()+(q/'AU-sweep.f32').read_bytes())
subprocess.run([app,q/'portable-ir.f32',q/'AU-grid.f32',q/'portable-motion.f32'],check=True)
