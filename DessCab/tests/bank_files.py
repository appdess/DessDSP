"""Access only the generated WAV bank in the private verification suite."""
import os
from pathlib import Path
NAMES=('Three 412','BASALT','Grove 412')
def bank_dir(out):
    return Path(os.environ.get('DESSCAB_BANK',out/'DessCab Collection'/'IRs'))
