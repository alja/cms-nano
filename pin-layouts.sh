#!/bin/bash
# Builds and pins the class layouts of the NanoAOD files in a list, one file
# per layout, in this cms-nano's class cache (nano-classes/), several at a
# time: for a service, before a new build goes live, so that users don't wait
# a minute for each. Layouts that are ready already are only pinned. Ends with
# PIN-LAYOUTS OK, or PIN-LAYOUTS FAILED and exit 1 if a file's layout is not
# ready, e.g. because the file was deleted from EOS.
#
#   ./pin-layouts.sh [-j <jobs>] [-k <keytab> <principal>] [<file list>]
#
#   -j   builds at a time, default 8; each takes about a minute and 1-2 GB
#   -k   get the Kerberos ticket for EOS from a keytab, with k5start;
#        without it, files on EOS need a ticket from kinit
#   <file list>  default pin-files.txt next to this script; lines starting
#        with # and empty lines are skipped, relative paths are read from
#        this directory
#
# Needs ROOT set up (thisroot.sh) and nano-cache built (make nano-cache).
# The build logs, one per file, and the final nano-cache --status go to a new
# directory in $TMPDIR (default /tmp), printed at the start.

set -u
C=$(cd "$(dirname "$0")" && pwd)
usage() { echo "usage: $0 [-j <jobs>] [-k <keytab> <principal>] [<file list>]" >&2; exit 2; }
J=8
K=()
while [ $# -gt 0 ]; do
  case $1 in
    -j) [ $# -ge 2 ] || usage; J=$2; shift 2 ;;
    -k) [ $# -ge 3 ] || usage; K=(k5start -q -f "$2" "$3" --); shift 3 ;;
    -*) usage ;;
    *) break ;;
  esac
done
[ $# -le 1 ] || usage
L=${1:-$C/pin-files.txt}
[ -s "$L" ] || { echo "no file list $L" >&2; usage; }
L=$(realpath "$L")
[ -x "$C/nano-cache" ] || { echo "$C/nano-cache is not built: make nano-cache" >&2; exit 2; }
command -v root-config > /dev/null || { echo "ROOT is not set up: source <ROOT>/bin/thisroot.sh" >&2; exit 2; }
# the layouts are compiled with the root-config found here, and must match the ROOT nano-cache runs with
R=$(ldd "$C/nano-cache" | awk '/libCore\.so/ {print $3}')
if [ "$(dirname "$R")" != "$(root-config --libdir)" ]; then
  echo "nano-cache runs with the ROOT in $(dirname "$R"), but root-config is $(command -v root-config): source the thisroot.sh of that ROOT" >&2
  exit 2
fi
mapfile -t F < <(grep -v '^#' "$L" | grep .)
[ ${#F[@]} -gt 0 ] || { echo "no files in $L" >&2; exit 2; }
if [ ${#K[@]} = 0 ] && printf '%s\n' "${F[@]}" | grep -q '^/eos/' && ! klist -s 2> /dev/null; then
  echo "the files on EOS need a Kerberos ticket: kinit, or -k <keytab> <principal>" >&2
  exit 2
fi

cd "$C" || exit 2
O=$(mktemp -d "${TMPDIR:-/tmp}/pin-layouts-$(date +%Y%m%d-%H%M%S)-XXXX") || exit 2
T0=$(date +%s)
echo "$(date '+%F %T') ${#F[@]} files, $J at a time, cache $C/nano-classes, ROOT $(root-config --version), logs $O"

one() { # <number> <file>
  local t rc
  t=$(date +%s)
  nice -n 10 ./nano-cache --pin "$2" > "$O/$1.log" 2>&1
  rc=$?
  echo "$(date +%T) $1 exit $rc, $(($(date +%s) - t)) s  $2"
}
export -f one
export O
printf '%s\n' "${F[@]}" | awk '{print NR, $0}' | "${K[@]}" xargs -P "$J" -L 1 bash -c 'one "$0" "$1"'

"${K[@]}" ./nano-cache --status "${F[@]}" > "$O/status.txt" 2> "$O/status.err"
ready=$(grep -c '^ready ' "$O/status.txt")
bad=$((${#F[@]} - ready))
grep -v '^ready ' "$O/status.txt"
echo "$(date '+%F %T') $ready of ${#F[@]} files ready, $(awk '$1 == "ready" {print $2}' "$O/status.txt" | sort -u | wc -l) layouts, $(($(date +%s) - T0)) s"
if [ $bad = 0 ]; then
  echo "PIN-LAYOUTS OK"
else
  echo "PIN-LAYOUTS FAILED: $bad file(s) without a ready layout, see $O"
  exit 1
fi
