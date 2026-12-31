#!/bin/sh
# Mounts an image of your own Boss Rally CD while the game runs (Linux, with Wine or Proton): put it in front of the
# game's command in any launcher.
#
#   Lutris:  System options > Command prefix:  /path/to/boss-rally-cd.sh
#   Steam:   Launch options:                   /path/to/boss-rally-cd.sh %command%
#   Heroic:  Wrapper command:                  /path/to/boss-rally-cd.sh
#   By hand: boss-rally-cd.sh wine "/path/to/Boss Rally/BossRally.exe"
#
# Keep the image (a .cue with its .bin files, or an .iso) in a folder named CD inside the game's folder, next to
# BossRally.exe: the script finds the game's folder from the command it is given. --image <file> (or BOSS_RALLY_IMAGE)
# uses another image instead.
#
# The image (cue/bin, iso...) is loaded into a CDEmu virtual drive, mounted, and given a drive letter in the game's Wine
# prefix (WINEPREFIX, or Proton's STEAM_COMPAT_DATA_PATH/pfx). When the game ends the image is unloaded again, if this
# script loaded it. The game itself is never changed. Needs CDEmu (cdemu, with the vhba module) and udisks2.
# There is no Windows version: on Windows, mount the image or insert the CD by hand.

log() { printf 'boss-rally-cd: %s\n' "$*" >&2; }

image=
while [ $# -gt 0 ]; do
    case $1 in
        --image) image=$2; shift 2 ;;
        --image=*) image=${1#--image=}; shift ;;
        --) shift; break ;;
        *) break ;;
    esac
done
[ -n "$image" ] || image=$BOSS_RALLY_IMAGE
if [ -z "$image" ]; then                            # <game folder>/CD/*.cue or *.iso, from the .exe in the command
    for arg in "$@"; do
        case $arg in
            *.exe|*.EXE)
                game=$(dirname -- "$arg")
                for f in "$game"/CD/*.cue "$game"/CD/*.CUE "$game"/CD/*.iso "$game"/CD/*.ISO; do
                    [ -f "$f" ] && { image=$f; break 2; }
                done ;;
        esac
    done
fi
[ $# -gt 0 ] || { log "usage: boss-rally-cd.sh --image <image> <game command...>"; exit 2; }

loaded=
dev=
if [ -z "$image" ] || [ ! -f "$image" ]; then
    log "no image (--image or BOSS_RALLY_IMAGE): starting the game without the CD"
elif ! command -v cdemu >/dev/null 2>&1; then
    log "cdemu is not installed: starting the game without the CD"
else
    # A drive that already holds this image is used as it is.
    slot=$(cdemu status 2>/dev/null | awk -v img="$image" 'NR > 2 && $2 == "True" && substr($0, index($0, $3)) == img { print $1; exit }')
    if [ -z "$slot" ]; then
        slot=$(cdemu status 2>/dev/null | awk 'NR > 2 && $2 == "False" { print $1; exit }')
        if [ -n "$slot" ] && cdemu load "$slot" "$image" >/dev/null 2>&1; then
            loaded=$slot
        else
            log "could not load the image into a CDEmu drive: starting the game without the CD"
            slot=
        fi
    fi
    if [ -n "$slot" ]; then
        dev=$(cdemu device-mapping 2>/dev/null | awk -v s="$slot" 'NR > 1 && $1 == s { print $2; exit }')
        mnt=
        i=0
        while [ -n "$dev" ] && [ $i -lt 20 ]; do         # the desktop may mount it by itself
            mnt=$(lsblk -no MOUNTPOINT "$dev" 2>/dev/null | head -n1)
            [ -n "$mnt" ] && break
            [ $i -eq 6 ] && udisksctl mount -b "$dev" >/dev/null 2>&1
            sleep 0.5
            i=$((i + 1))
        done
        prefix=${WINEPREFIX:-}
        [ -z "$prefix" ] && [ -n "${STEAM_COMPAT_DATA_PATH:-}" ] && prefix=$STEAM_COMPAT_DATA_PATH/pfx
        if [ -n "$mnt" ] && [ -d "$prefix/dosdevices" ]; then
            dd=$prefix/dosdevices
            letter=
            for l in d e f g h i j k l m n o p q r s t u v w x y; do    # a letter that already points at this drive
                [ "$(readlink "$dd/$l::" 2>/dev/null)" = "$dev" ] && { letter=$l; break; }
            done
            if [ -z "$letter" ]; then
                for l in e f g h i j k l m n o p q r s t u v w x y d; do
                    [ -e "$dd/$l:" ] || [ -L "$dd/$l:" ] || [ -L "$dd/$l::" ] || { letter=$l; break; }
                done
            fi
            if [ -n "$letter" ]; then
                ln -sfn "$mnt" "$dd/$letter:"
                ln -sfn "$dev" "$dd/$letter::"
                log "the CD is drive ${letter}: ($dev, $mnt)"
            fi
        elif [ -z "$mnt" ]; then
            log "the CD drive $dev did not get mounted"
        else
            log "no Wine prefix found (WINEPREFIX or STEAM_COMPAT_DATA_PATH): Wine finds the drive by itself, if it can"
        fi
    fi
fi

"$@"
status=$?
# BossRally.exe (the intro) starts BRally.exe (the game) and may end first: wait for the game too.
while pgrep -i -x 'BossRally.exe|BRally.exe' >/dev/null 2>&1; do sleep 1; done

if [ -n "$loaded" ]; then
    [ -n "$dev" ] && udisksctl unmount -b "$dev" >/dev/null 2>&1
    cdemu unload "$loaded" >/dev/null 2>&1 && log "image unloaded"
fi
exit $status
