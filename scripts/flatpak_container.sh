#!/bin/sh
# Prepares Flathub's builder container (Fedora) for scripts/linux_flatpak.py:
# Python and Git for the scripts, a machine id for the session bus of `flatpak run`,
# and the checkout, owned by the runner's user, accepted by Git running as root.
set -eu
missing=""
command -v python3 >/dev/null 2>&1 || missing="$missing python3"
command -v git >/dev/null 2>&1 || missing="$missing git-core"
if [ -n "$missing" ]; then
    # shellcheck disable=SC2086 # one word per package
    dnf install -y $missing
fi
[ -s /etc/machine-id ] || tr -d - < /proc/sys/kernel/random/uuid > /etc/machine-id
git config --global --add safe.directory "${GITHUB_WORKSPACE:-$PWD}"
