"""Read the deployment pins supplied to the build container."""
import json
from pathlib import Path

PROFILE = json.loads(Path('/profile.json').read_bytes())
