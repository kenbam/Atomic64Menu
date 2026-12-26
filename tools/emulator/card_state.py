#!/usr/bin/env python3
"""card_state.py CARD_IMAGE STATE NEW_IMAGE: makes the card image that a run with RIG_CARD_STATE=STATE left."""
import shutil
import struct
import sys

image, state, result = sys.argv[1:]
shutil.copyfile(image, result)
with open(state, 'rb') as changes, open(result, 'r+b') as card:
    while entry := changes.read(8 + 512):
        card.seek(struct.unpack('<Q', entry[:8])[0] * 512)
        card.write(entry[8:])
