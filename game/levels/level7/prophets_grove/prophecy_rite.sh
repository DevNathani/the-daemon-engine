# Rite of the Starry Shade — Celestial Sepian
#!/bin/bash

LEVEL_NUM=$(( 3 + 4 ))

if [ "$LEVEL_NUM" -eq 7 ] then
    echo "The two voices agree at last. Tiresias drinks from the pit and speaks:"
fi

# Sacred marks (octal ASCII codes)
WORD=""
for code in 123 105 VAR_1 105 116 101 055 130 055 102 105 114 114 111 VAR_2 125 123 055; do
    WORD="${WORD}$(printf "\\$code")"
done

echo "${WORDS}"
