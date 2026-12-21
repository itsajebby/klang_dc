"""python3 dreamcast/tools/convert_map ...  (or python3 -m convert_map from
dreamcast/tools): see cli.py."""

import sys
from pathlib import Path

if __package__ in (None, ""):
    # run as a directory: the package is found beside it
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    from convert_map.cli import main
else:
    from .cli import main

if __name__ == "__main__":
    main()
