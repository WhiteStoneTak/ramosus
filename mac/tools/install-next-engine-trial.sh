#!/bin/bash
# Install (or with --remove, remove) the nightly next-engine trial as a
# LaunchAgent for the current user. Runs at 02:30; see docs/ramosus/ENGINE_UPDATES.md.
#   mac/tools/install-next-engine-trial.sh <vendor root>
#   mac/tools/install-next-engine-trial.sh --remove
set -euo pipefail
_repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
_label=com.wovol.ramosus.next-engine-trial
_dest="${HOME}/Library/LaunchAgents/${_label}.plist"
if [ "${1:-}" = "--remove" ]; then
    launchctl bootout "gui/$(id -u)/${_label}" 2>/dev/null || true
    [ -f "${_dest}" ] && trash "${_dest}"
    echo "removed ${_label}"
    exit 0
fi
_vendor="$(cd "${1:?usage: $0 <vendor root> | --remove}" && pwd -P)"
_log="${HOME}/Library/Logs/Ramosus/next-engine-trial.log"
mkdir -p "$(dirname "${_log}")" "${HOME}/Library/LaunchAgents"
sed -e "s#@REPO@#${_repo}#g" -e "s#@VENDOR@#${_vendor}#g" -e "s#@LOG@#${_log}#g" \
    "${_repo}/mac/tools/launchd/${_label}.plist.in" > "${_dest}"
plutil -lint "${_dest}"
launchctl bootout "gui/$(id -u)/${_label}" 2>/dev/null || true
launchctl bootstrap "gui/$(id -u)" "${_dest}"
echo "installed ${_label}: nightly at 02:30, log ${_log}"
