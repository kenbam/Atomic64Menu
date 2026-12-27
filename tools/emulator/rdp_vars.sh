#!/bin/bash
# rdp_vars.sh MENU_ELF: prints the settings for run.sh that check every RDP command and the memory it reads.
nm="${N64_INST:?}/bin/mips64-elf-nm"
"$nm" "$1" | awk '{ a[$3] = $1 } END {
    print "RIG_RDP=1"
    print "RIG_HEAP=" a["_malloc_r"] "," a["_free_r"] "," a["_memalign_r"] "," a["_realloc_r"]
    print "RIG_RDP_DYNAMIC=" a["rspq_rdp_dynamic_buffers"]
}'
