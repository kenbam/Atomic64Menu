#!/bin/bash
# jail.sh COMMAND...: runs without network, credentials, or Windows drives.
# CARD_IMG=FILE is the only outside file the command can see, as $RIG_CARD.
exec unshare -rnm --propagation private bash -c '
set -e
if [ -n "$CARD_IMG" ]; then
    export RIG_CARD=$HOME/.rig_card
    touch "$RIG_CARD"
    mount --bind "$CARD_IMG" "$RIG_CARD"
fi
for dir in /mnt ~/.ssh ~/.aws ~/.config ~/.gnupg ~/.docker; do
    if [ -d "$dir" ]; then mount -t tmpfs none "$dir"; fi
done
ip link set lo up
exec "$@"' jail "$@"
