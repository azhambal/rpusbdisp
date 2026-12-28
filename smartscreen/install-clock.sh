#!/bin/sh
# Install into the current user's manager, preserving machine-local drop-ins.
set -eu

if [ "$(id -u)" -eq 0 ]; then
    echo "Run install-clock.sh as the desktop user, without sudo." >&2
    exit 1
fi

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
cd "$here"
rule=98-ccdisp-clock.rules
if ! cmp -s "udev/$rule" "/etc/udev/rules.d/$rule"; then
    echo "Install the panel rule first: sudo ./install-udev.sh" >&2
    exit 1
fi
units=${XDG_CONFIG_HOME:-"$HOME/.config"}/systemd/user
mkdir -p "$units"
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

# Validate the new units before disabling either version of the old service.
/usr/bin/python3 -c 'from ccdisp import clock, ready'
udevadm verify "udev/$rule"
for unit in ccdisp-clock.service ccdisp-clock-login.service; do
    # A checkout may be outside ~/GitHub. Escape systemd specifier literals.
    awk '/^WorkingDirectory=/ {
        dir = ENVIRON["PWD"]
        gsub(/%/, "%%", dir)
        print "WorkingDirectory=" dir
        next
    } { print }' "systemd/$unit" > "$stage/$unit"
done
systemd-analyze --user verify "$stage/ccdisp-clock.service" "$stage/ccdisp-clock-login.service"

# Remove the old login dependency before replacing the formerly enabled unit.
case $(systemctl --user is-enabled ccdisp-clock.service 2>/dev/null || true) in
    enabled) systemctl --user disable --now ccdisp-clock.service ;;
esac
listener="$units/ccdisp-hotplug.service"
if [ -f "$listener" ] && grep -Fxq 'ExecStart=/usr/bin/python3 -m ccdisp.hotplug' "$listener"; then
    systemctl --user disable --now ccdisp-hotplug.service
    rm -- "$listener"
fi
install -m 0644 "$stage/ccdisp-clock.service" "$stage/ccdisp-clock-login.service" "$units/"
systemctl --user daemon-reload
systemctl --user enable --now ccdisp-clock-login.service
