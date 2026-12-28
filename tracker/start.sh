#!/bin/zsh
# Farwing-Tracker starten. Beim ersten Mal wird die Python-Umgebung eingerichtet.
# Aufruf: tracker/start.sh            (nur Kopf)
#         tracker/start.sh --arms     (Arme + Kopf)
set -e
cd "$(dirname "$0")"
if [[ ! -x .venv/bin/python ]]; then
  PY=$(command -v python3.12 || command -v python3)
  echo "Richte Python-Umgebung ein ($PY) …"
  "$PY" -m venv .venv
  .venv/bin/pip install -q --upgrade pip
  .venv/bin/pip install -q -r requirements.txt
fi
exec .venv/bin/python farwing_tracker.py "$@"
