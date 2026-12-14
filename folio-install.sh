#!/bin/bash
# Install Folio onto this manuscript. Run as root, with the source tree as $1.
set -euo pipefail
export PATH="/usr/local/sbin:/usr/sbin:/sbin:/usr/local/bin:/usr/bin:/bin"

src=${1:-$(dirname "$(readlink -f "$0")")}
[ -f "$src/folio-book.c" ] || { echo "missing Folio sources in $src" >&2; exit 1; }
[ "$(id -u)" -eq 0 ] || { echo "folio-install must be root" >&2; exit 1; }

install -d -m 755 /usr/local/bin /usr/local/sbin /usr/local/src/folio \
  /usr/share/folio /usr/share/applications /var/lib/folio/ledger

install -m 755 "$src/folio" /usr/local/bin/folio
install -m 755 "$src/folio-record" /usr/local/sbin/folio-record
install -m 755 "$src/folio-iso" /usr/local/sbin/folio-iso
install -m 755 "$src/folio-press" /usr/local/sbin/folio-press
install -m 755 "$src/folio-fix-root" /usr/local/sbin/folio-fix-root
install -m 755 "$src/folio-build" /usr/local/sbin/folio-build
install -m 755 "$src/folio-accounts" /usr/local/sbin/folio-accounts
install -m 755 "$src/folio-look" /usr/local/bin/folio-look
install -m 755 "$src/folio-install.sh" /usr/local/sbin/folio-install.sh
install -m 644 "$src/folio-book.c" /usr/local/src/folio/folio-book.c
install -m 644 "$src/wallpaper.png" /usr/share/folio/wallpaper.png
install -m 644 "$src/panel.png" /usr/share/folio/panel.png
install -m 644 "$src/icon.png" /usr/share/folio/icon.png
install -m 644 "$src/COLOPHON" /usr/share/folio/COLOPHON
for f in folio folio-record folio-iso folio-press folio-fix-root folio-build folio-accounts folio-look folio-install.sh folio-book.c; do
  install -m 644 "$src/$f" "/usr/local/src/folio/$f"
done
chmod 755 /usr/local/src/folio/folio /usr/local/src/folio/folio-record \
  /usr/local/src/folio/folio-iso /usr/local/src/folio/folio-press \
  /usr/local/src/folio/folio-fix-root /usr/local/src/folio/folio-build \
  /usr/local/src/folio/folio-accounts \
  /usr/local/src/folio/folio-look /usr/local/src/folio/folio-install.sh

if [ ! -f /etc/os-release.lfs ]; then
  cp -a /etc/os-release /etc/os-release.lfs
fi
cat > /etc/os-release << 'EOF'
NAME="Folio"
PRETTY_NAME="Folio 13.1 (manuscript)"
ID=folio
VERSION="13.1"
VERSION_ID=13.1
VERSION_CODENAME=manuscript
ANSI_COLOR="0;31"
EOF
printf 'Folio 13.1 (manuscript) \\n \\l\n\n' > /etc/issue
cat > /etc/folio-release << 'EOF'
Folio 13.1
edition: manuscript
base: Linux From Scratch 13.1-systemd
EOF
if [ -f /etc/machine-info ]; then
  grep -v '^PRETTY_HOSTNAME=' /etc/machine-info > /var/lib/folio/machine-info.new || true
  cat /var/lib/folio/machine-info.new > /etc/machine-info
  rm -f /var/lib/folio/machine-info.new
fi
echo 'PRETTY_HOSTNAME=Folio' >> /etc/machine-info

# User sessions list Folio and the account. Root keeps the machine name.
cat > /etc/profile.d/folio-name.sh << 'EOF'
# User sessions list Folio and the account. Root keeps the machine name.
if [ "$(/usr/bin/id -u)" -eq 0 ]; then
  return 0
fi
HOSTNAME=folio
export -n HOSTNAME
if [ -z "${PS1-}" ]; then
  return 0
fi
case ${TERM-} in
  dumb) ;;
  *) PS1='\[\e]0;\u@folio:\w\a\]\u@folio:\w\$ ' ;;
esac
EOF
chmod 644 /etc/profile.d/folio-name.sh

if [ ! -f /etc/profile ]; then
  cat > /etc/profile << 'EOF'
# Begin /etc/profile
if [ -r /etc/profile.d/folio-name.sh ]; then
  . /etc/profile.d/folio-name.sh
fi
# End /etc/profile
EOF
fi

cat > /etc/skel/.bashrc << 'EOF'
# User sessions list Folio and the account. Root does not read this file.
if [ -r /etc/profile.d/folio-name.sh ]; then
  . /etc/profile.d/folio-name.sh
fi
EOF
cat > /etc/skel/.bash_profile << 'EOF'
if [ -f "$HOME/.bashrc" ]; then
  . "$HOME/.bashrc"
fi
EOF

vaan_group=$(/usr/bin/id -gn vaan)
if [ ! -e /home/vaan/.bashrc ]; then
  install -m 644 -o vaan -g "$vaan_group" /etc/skel/.bashrc /home/vaan/.bashrc
elif ! grep -q folio-name.sh /home/vaan/.bashrc; then
  printf '\n# User sessions list Folio and the account. Root does not read this file.\nif [ -r /etc/profile.d/folio-name.sh ]; then\n  . /etc/profile.d/folio-name.sh\nfi\n' >> /home/vaan/.bashrc
  chown vaan:"$vaan_group" /home/vaan/.bashrc
fi
if [ ! -e /home/vaan/.bash_profile ]; then
  install -m 644 -o vaan -g "$vaan_group" /etc/skel/.bash_profile /home/vaan/.bash_profile
fi

cat > /usr/local/bin/hostname << 'EOF'
#!/bin/sh
# User sessions list Folio. Root keeps the machine name.
if [ "$(/usr/bin/id -u)" -eq 0 ]; then
  exec /usr/bin/hostname "$@"
fi
if [ "$#" -eq 0 ]; then
  printf '%s\n' folio
  exit 0
fi
exec /usr/bin/hostname "$@"
EOF
chmod 755 /usr/local/bin/hostname

cat > /usr/local/bin/uname << 'EOF'
#!/bin/sh
# User sessions list Folio where the kernel would name the machine. Root does not.
if [ "$(/usr/bin/id -u)" -eq 0 ]; then
  exec /usr/bin/uname "$@"
fi
real=$(/usr/bin/uname -n)
out=$(/usr/bin/uname "$@")
if [ "$out" = "$real" ]; then
  printf '%s\n' folio
  exit 0
fi
printf '%s\n' "$out" | awk -v h="$real" -v n=folio '{ for (i = 1; i <= NF; i++) if ($i == h) $i = n; print }'
EOF
chmod 755 /usr/local/bin/uname

python3 - << 'PY'
from pathlib import Path
p = Path("/etc/lightdm/lightdm-gtk-greeter.conf")
text = p.read_text() if p.exists() else "[greeter]\n"
lines = []
seen_bg = False
seen_user = False
for line in text.splitlines():
    if line.startswith("background="):
        lines.append("background=/usr/share/folio/wallpaper.png")
        seen_bg = True
    elif line.startswith("user-background="):
        lines.append("user-background=false")
        seen_user = True
    else:
        lines.append(line)
if not seen_bg:
    if "[greeter]" not in text:
        lines.append("[greeter]")
    lines.append("background=/usr/share/folio/wallpaper.png")
if not seen_user:
    lines.append("user-background=false")
p.parent.mkdir(parents=True, exist_ok=True)
p.write_text("\n".join(lines) + "\n")
PY

cat > /etc/sudoers.d/folio << 'EOF'
vaan ALL=(root) NOPASSWD: /usr/local/sbin/folio-record
EOF
chmod 440 /etc/sudoers.d/folio
if ! visudo -cf /etc/sudoers.d/folio; then
  rm -f /etc/sudoers.d/folio
  echo "sudoers rejected" >&2
  exit 1
fi

python3 - << 'PY'
from pathlib import Path
hook = '''
# folio-ledger
if [ "${status:-1}" -eq 0 ] && [ -x /usr/local/sbin/folio-record ]; then
  case " ${args[*]:-$*} " in
    *" -Q"*|*" -Ss"*|*" -Si"*|*" -F"*) ;;
    *) /usr/local/sbin/folio-record "Sealed volume" "${args[*]:-$*}" || true ;;
  esac
fi
'''
for path in (Path("/usr/local/sbin/arch-pacman"), Path("/usr/local/sbin/arch-flatpak")):
    if not path.exists():
        continue
    text = path.read_text()
    if "folio-ledger" in text:
        continue
    lines = text.splitlines()
    idx = None
    for i, line in enumerate(lines):
        if line.strip().startswith("exit"):
            idx = i
    if idx is None:
        lines.append(hook.strip())
    else:
        lines.insert(idx, hook.strip())
    path.write_text("\n".join(lines) + "\n")
PY

if ! gcc -O2 -Wall -Wextra -Wno-deprecated-declarations \
    -o /usr/local/bin/folio-book /usr/local/src/folio/folio-book.c \
    $(pkg-config --cflags --libs gtk+-3.0); then
  echo COMPILE_FAILED
  exit 1
fi
install -m 644 "$src/folio.desktop" /usr/share/applications/folio.desktop

seed() {
  local title=$1 body=$2
  if grep -q "title: ${title}" /var/lib/folio/ledger/*.md 2>/dev/null; then
    return 0
  fi
  /usr/local/sbin/folio-record "$title" "$body"
}
seed "This manuscript is Folio" "Folio is an edition of Linux From Scratch 13.1-systemd. User sessions list Folio and the account. Root keeps the machine name."
seed "Programs stay in the sealed volume" "Programs from /arch are pressed into the Xfce menu. Their libraries stay in /arch and are not mixed into this root."
seed "Programs are built onto the manuscript" "folio build takes a source tarball or an https URL, compiles it with this system's toolchain, and installs it into /usr. The archive stays in /sources. A public press leaves /sources out. Flatpak remains for large applications."
seed "Flatpak starts after pivot_root" "The kernel refuses a user namespace while a process is chrooted, and bubblewrap 0.13 refuses a setuid copy. /arch/usr/bin/bwrap stays mode 755, and arch-run pivots into /arch before Flatpak starts."
seed "The ledger is append-only" "folio log adds a page under /var/lib/folio/ledger. Installs made with arch-pacman and arch-flatpak are recorded after they succeed."
seed "An edition can be pressed" "folio iso writes a bootable disc. The public edition leaves out personal homes, /sources, and package caches, and it does not carry this machine's account. The disc signs in as live. The published password is folio."
seed "The book refuses the running disk" "folio-book is the graphical installer. A disk press asks for a new account. It will not press the disk it is running from."

if /usr/local/sbin/folio-iso --initrd; then
  echo INITRD_OK
else
  echo INITRD_FAILED
fi
echo FOLIO_INSTALLED
